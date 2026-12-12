#pragma once

#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <type_traits>

namespace Nexus::AITransport
{
namespace Tests { struct FChannelTestAccess; }

enum class ETransportStatus : std::uint8_t
{
	Success,
	Empty,
	Full,
	Closed,
	InvalidPayload,
	NotPrepared,
	InvalidConfiguration,
	CapacityExceeded,
	AllocationFailure,
	UnsupportedPlatform,
	DuplicateId,
	DuplicatePair,
	StaleEndpoint,
	StalePair,
	EndpointCapacity,
	PairCapacity,
	RetirementCapacity,
	IdentityExhausted,
	Busy,
	SnapshotSlotsFull,
	LeaseLimit,
	RevisionNotIncreasing,
	StaleCutoff,
	StaleTicket,
	AlreadyCompleted,
	RequestCapacity,
	RecordingFull,
	RolesAlreadyOpened,
	CloneBudgetExhausted
};

struct FChannelCutoff
{
	[[nodiscard]] bool IsClosed() const noexcept { return bClosed; }
private:
	template <typename, std::size_t> friend class TSpscChannel;
	std::uint64_t Identity = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Start = 0;
	std::uint64_t End = 0;
	bool bClosed = false;
};

struct FChannelConfig
{
	std::uint32_t Slots = 64;
	std::size_t MaxPayloadBytes = 256;
	std::size_t MaxReservedBytes = 16 * 1024 * 1024;
};

struct FChannelCapacity
{
	std::size_t ReservedBytes = 0;
	std::size_t AllocationCount = 0;
	bool operator==(const FChannelCapacity&) const = default;
};

template <typename THeader, std::size_t PayloadCapacity> struct TMessage
{
	THeader Header{};
	std::uint32_t PayloadBytes = 0;
	std::array<std::byte, PayloadCapacity> Payload{};
};

namespace Detail
{
inline std::atomic_uint64_t NextChannelIdentity{1};
[[nodiscard]] inline std::uint64_t AcquireChannelIdentity() noexcept
{
	std::uint64_t Candidate = NextChannelIdentity.load(std::memory_order_relaxed);
	while (Candidate != (std::numeric_limits<std::uint64_t>::max)())
	{
		if (NextChannelIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}
}

// Header schemas must contain only pointer-free values, with no callbacks, engine objects or thread-affine ownership.
// Traits cannot inspect nested pointer fields. Representations are copied without invoking header constructors or assignment.
// One producer and one consumer may transfer threads only while quiescent. Prepare/destruction require ALL operations,
// including Close, quiescent. Closed forbids later publication but does not prove a producer has returned from copying;
// retain storage until every role/control caller has returned or joined. Close may overlap push/pop on any thread.
// Successful preparation discards queued values and reopens; failed preparation preserves the entire prior channel.
// Capacity measures slot representations, excluding the containing object and allocator metadata.

template <typename THeader, std::size_t PayloadCapacity> class TSpscChannel final
{
	static_assert(std::is_trivially_copyable_v<THeader> && std::is_standard_layout_v<THeader>);
	static_assert(std::is_nothrow_copy_assignable_v<THeader> && std::is_nothrow_default_constructible_v<THeader>);
	static_assert(PayloadCapacity <= std::numeric_limits<std::uint32_t>::max());

public:
	using FMessage = TMessage<THeader, PayloadCapacity>;

	TSpscChannel() noexcept = default;
	TSpscChannel(const TSpscChannel&) = delete;
	TSpscChannel& operator=(const TSpscChannel&) = delete;
	TSpscChannel(TSpscChannel&&) = delete;
	TSpscChannel& operator=(TSpscChannel&&) = delete;

	[[nodiscard]] static ETransportStatus Measure(const FChannelConfig& Config, FChannelCapacity& Out) noexcept
	{
		constexpr std::uint32_t MaxSlots = std::uint32_t{1} << 31;
		if (Config.Slots == 0 || !std::has_single_bit(Config.Slots) || Config.Slots > MaxSlots
			|| Config.MaxPayloadBytes > PayloadCapacity)
		{
			return ETransportStatus::InvalidConfiguration;
		}
		if (Config.Slots > RuntimeSupport::FBuffer<std::byte>::max_size() / sizeof(FMessage)
			|| Config.Slots > Config.MaxReservedBytes / sizeof(FMessage))
		{
			return ETransportStatus::CapacityExceeded;
		}
		const std::atomic_uint64_t Probe{0};
		if (!Probe.is_lock_free())
		{
			return ETransportStatus::UnsupportedPlatform;
		}
		Out = {static_cast<std::size_t>(Config.Slots) * sizeof(FMessage), 1};
		return ETransportStatus::Success;
	}

	[[nodiscard]] ETransportStatus Prepare(const FChannelConfig& Config) noexcept
	{
		FChannelCapacity Capacity;
		const ETransportStatus Valid = Measure(Config, Capacity);
		if (Valid != ETransportStatus::Success)
		{
			return Valid;
		}
		if (Identity == 0 || PrepareGeneration == (std::numeric_limits<std::uint64_t>::max)())
		{
			return ETransportStatus::IdentityExhausted;
		}
		RuntimeSupport::FBuffer<std::byte> Candidate;
		if (!Candidate.TryResize(Capacity.ReservedBytes))
		{
			return ETransportStatus::AllocationFailure;
		}
		Storage.swap(Candidate);
		Configuration = Config;
		ReadCursor.store(0, std::memory_order_relaxed);
		WriteState.store(0, std::memory_order_relaxed);
		++PrepareGeneration;
		bPrepared = true;
		return ETransportStatus::Success;
	}

	[[nodiscard]] ETransportStatus TryPush(const FMessage& Message) noexcept
	{
		FReservation Reservation;
		const ETransportStatus Prepared = PreparePush(Message, Reservation);
		return Prepared == ETransportStatus::Success ? PublishPush(Reservation) : Prepared;
	}

	[[nodiscard]] ETransportStatus TryPop(FMessage& Out) noexcept
	{
		if (!bPrepared)
		{
			return ETransportStatus::NotPrepared;
		}
		const std::uint64_t Read = ReadCursor.load(std::memory_order_relaxed);
		const std::uint64_t Published = WriteState.load(std::memory_order_acquire);
		if (((Published - Read) & CursorMask) == 0)
		{
			return (Published & ClosedBit) != 0 ? ETransportStatus::Closed : ETransportStatus::Empty;
		}
		const std::size_t Offset = static_cast<std::size_t>(Read & (Configuration.Slots - 1)) * sizeof(FMessage);
		std::memcpy(std::addressof(Out), Storage.data() + Offset, sizeof(FMessage));
		ReadCursor.store((Read + 1) & CursorMask, std::memory_order_release);
		return ETransportStatus::Success;
	}

	[[nodiscard]] ETransportStatus CaptureCutoff(FChannelCutoff& Out) const noexcept
	{
		if (!bPrepared)
		{
			return ETransportStatus::NotPrepared;
		}
		FChannelCutoff Candidate;
		Candidate.Identity = Identity;
		Candidate.Generation = PrepareGeneration;
		Candidate.Start = ReadCursor.load(std::memory_order_relaxed);
		const std::uint64_t Published = WriteState.load(std::memory_order_acquire);
		Candidate.End = Published & CursorMask;
		Candidate.bClosed = (Published & ClosedBit) != 0;
		Out = Candidate;
		return ETransportStatus::Success;
	}

	[[nodiscard]] ETransportStatus TryPopThrough(const FChannelCutoff& Cutoff, FMessage& Out) noexcept
	{
		if (!bPrepared)
		{
			return ETransportStatus::NotPrepared;
		}
		const std::uint64_t Read = ReadCursor.load(std::memory_order_relaxed);
		if (Cutoff.Identity != Identity || Cutoff.Generation != PrepareGeneration
			|| ((Read - Cutoff.Start) & CursorMask) > ((Cutoff.End - Cutoff.Start) & CursorMask))
		{
			return ETransportStatus::StaleCutoff;
		}
		if (Read == Cutoff.End)
		{
			return Cutoff.bClosed ? ETransportStatus::Closed : ETransportStatus::Empty;
		}
		return TryPop(Out);
	}

	void Close() noexcept { WriteState.fetch_or(ClosedBit, std::memory_order_acq_rel); }

	// All producer, consumer and control operations must be quiescent; retained storage/configuration are reused.
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept
	{
		if (!bPrepared)
		{
			return ETransportStatus::NotPrepared;
		}
		if (Identity == 0 || PrepareGeneration == (std::numeric_limits<std::uint64_t>::max)())
		{
			return ETransportStatus::IdentityExhausted;
		}
		++PrepareGeneration;
		ReadCursor.store(0, std::memory_order_relaxed);
		WriteState.store(0, std::memory_order_relaxed);
		return ETransportStatus::Success;
	}

private:
	friend struct Tests::FChannelTestAccess;
	friend class FReplyWriter;
	friend class FRequestChannel;
	static constexpr std::uint64_t ClosedBit = std::uint64_t{1} << 63;
	static constexpr std::uint64_t CursorMask = ClosedBit - 1;

	struct FReservation
	{
		std::uint64_t Expected = 0;
		bool bReady = false;
	};

	[[nodiscard]] ETransportStatus PreparePush(const FMessage& Message, FReservation& Out) noexcept
	{
		if (!bPrepared)
		{
			return ETransportStatus::NotPrepared;
		}
		const std::uint64_t Write = WriteState.load(std::memory_order_relaxed);
		if ((Write & ClosedBit) != 0)
		{
			return ETransportStatus::Closed;
		}
		if (Message.PayloadBytes > Configuration.MaxPayloadBytes)
		{
			return ETransportStatus::InvalidPayload;
		}
		const std::uint64_t Read = ReadCursor.load(std::memory_order_acquire);
		if (((Write - Read) & CursorMask) == Configuration.Slots)
		{
			return ETransportStatus::Full;
		}
		const std::size_t Offset = static_cast<std::size_t>(Write & (Configuration.Slots - 1)) * sizeof(FMessage);
		std::memcpy(Storage.data() + Offset, std::addressof(Message), sizeof(FMessage));
		Out = {Write, true};
		return ETransportStatus::Success;
	}

	[[nodiscard]] ETransportStatus PublishPush(FReservation& Reservation) noexcept
	{
		if (!Reservation.bReady)
		{
			return ETransportStatus::InvalidPayload;
		}
		Reservation.bReady = false;
		std::uint64_t Expected = Reservation.Expected;
		const std::uint64_t Next = (Expected + 1) & CursorMask;
		return WriteState.compare_exchange_strong(Expected, Next, std::memory_order_release, std::memory_order_relaxed)
			? ETransportStatus::Success : ETransportStatus::Closed;
	}

	RuntimeSupport::FBuffer<std::byte> Storage;
	FChannelConfig Configuration;
	std::atomic_uint64_t WriteState{0};
	std::atomic_uint64_t ReadCursor{0};
	const std::uint64_t Identity = Detail::AcquireChannelIdentity();
	std::uint64_t PrepareGeneration = 0;
	bool bPrepared = false;
};
}
