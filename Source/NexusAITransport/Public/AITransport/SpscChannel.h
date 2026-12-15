#pragma once
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <atomic>
#include <bit>
#include <array>
#include <memory>
#include <limits>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <utility>
#include <span>

namespace Nexus::AITransport
{
using U64 = std::uint64_t;
using U32 = std::uint32_t;
using Size = std::size_t;
using ByteView = std::span<const std::byte>;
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
using Status = ETransportStatus;
namespace Tests
{
struct FChannelTestAccess;
}
struct FChannelConfig
{
	U32 Slots = 64;
	Size MaxPayloadBytes = 256, MaxReservedBytes = 1 << 24;
};
struct FChannelCapacity
{
	Size ReservedBytes = 0, AllocationCount = 0;
	bool operator==(const FChannelCapacity&) const = default;
};
struct FChannelCutoff
{
	[[nodiscard]] bool IsClosed() const noexcept { return bClosed; }

private:
	template <class, Size> friend class TSpscChannel;
	U64 Identity = 0, Generation = 0, Start = 0, End = 0;
	bool bClosed = false;
};
template <class THeader, Size PayloadCapacity> struct TMessage
{
	THeader Header{};
	U32 PayloadBytes = 0;
	std::array<std::byte, PayloadCapacity> Payload{};
};
namespace Detail
{
inline std::atomic_uint64_t NextChannelIdentity{1};
inline U64 Issue(std::atomic_uint64_t& NextIdentity) noexcept
{
	auto Candidate = NextIdentity.load(std::memory_order_relaxed);
	while (Candidate != (std::numeric_limits<U64>::max)())
	{
		if (NextIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}
[[nodiscard]] inline U64 AcquireChannelIdentity() noexcept
{
	return Issue(NextChannelIdentity);
}
struct MoveOnly
{
	MoveOnly() = default;
	MoveOnly(MoveOnly&&) = default;
	MoveOnly& operator=(MoveOnly&&) = default;
};
}
// Schema values must be pointer-free and must have no callbacks, engine objects or thread-affine ownership.
// Header representations are copied directly. Type traits cannot detect nested pointers.
// Producer and consumer roles can change threads when quiescent. Prepare and destruction require all callers quiescent.
// Close may overlap push/pop. Retain the storage until all active callers have returned.
template <class THeader, Size PayloadCapacity> class TSpscChannel final
{
	static_assert(std::is_standard_layout_v<THeader> && std::is_trivially_copyable_v<THeader>
				  && std::is_nothrow_default_constructible_v<THeader> && std::is_nothrow_copy_assignable_v<THeader>
				  && PayloadCapacity <= UINT32_MAX);

public:
	using FMessage = TMessage<THeader, PayloadCapacity>;

private:
	friend struct Tests::FChannelTestAccess;
	friend class FRequestChannel;
	friend class FReplyWriter;
	static constexpr U64 ClosedBit = 1ULL << 63, CursorMask = ClosedBit - 1;
	RuntimeSupport::FBuffer<std::byte> Storage;
	FChannelConfig Configuration;
	std::atomic_uint64_t WriteState{0}, ReadCursor{0};
	const U64 Identity = Detail::AcquireChannelIdentity();
	U64 PrepareGeneration = 0;
	bool bPrepared = false;
	struct FReservation
	{
		U64 Expected = 0;
		bool bReady = false;
	};
	std::byte* SlotBytes(U64 Cursor) noexcept
	{
		return Storage.data() + sizeof(FMessage) * (Cursor & (Configuration.Slots - 1));
	}
	[[nodiscard]] Status PreparePush(const FMessage& Message, FReservation& Reservation) noexcept
	{
		if (!bPrepared)
		{
			return Status::NotPrepared;
		}
		const auto Write = WriteState.load(std::memory_order_relaxed);
		if (Write & ClosedBit)
		{
			return Status::Closed;
		}
		if (Configuration.MaxPayloadBytes < Message.PayloadBytes)
		{
			return Status::InvalidPayload;
		}
		if (Configuration.Slots == ((Write - ReadCursor.load(std::memory_order_acquire)) & CursorMask))
		{
			return Status::Full;
		}
		std::memcpy(SlotBytes(Write), std::addressof(Message), sizeof Message);
		Reservation = {Write, true};
		return Status::Success;
	}
	[[nodiscard]] Status PublishPush(FReservation& Reservation) noexcept
	{
		if (!std::exchange(Reservation.bReady, false))
		{
			return Status::InvalidPayload;
		}
		auto Expected = Reservation.Expected;
		if (WriteState.compare_exchange_strong(
				Expected, CursorMask & (Expected + 1), std::memory_order_release, std::memory_order_relaxed))
		{
			return Status::Success;
		}
		return Status::Closed;
	}
	bool Exhausted() const noexcept { return !Identity || PrepareGeneration == UINT64_MAX; }

public:
	TSpscChannel() noexcept = default;

	// Counts slot storage, excluding the containing object and allocator metadata.
	[[nodiscard]] static Status Measure(const FChannelConfig& Config, FChannelCapacity& Out) noexcept
	{
		if (Config.MaxPayloadBytes > PayloadCapacity || !std::has_single_bit(Config.Slots))
		{
			return Status::InvalidConfiguration;
		}
		if (Config.Slots > Config.MaxReservedBytes / sizeof(FMessage)
			|| Config.Slots > RuntimeSupport::FBuffer<std::byte>::max_size() / sizeof(FMessage))
		{
			return Status::CapacityExceeded;
		}
		if (!std::atomic_uint64_t{}.is_lock_free())
		{
			return Status::UnsupportedPlatform;
		}
		Out = {sizeof(FMessage) * Config.Slots, 1};
		return Status::Success;
	}

	// Successful preparation discards queued messages and reopens the lane. Failure preserves the prior lane.
	[[nodiscard]] Status Prepare(const FChannelConfig& Config) noexcept
	{
		FChannelCapacity Capacity;
		const auto Result = Measure(Config, Capacity);
		if (Result != Status::Success)
		{
			return Result;
		}
		if (Exhausted())
		{
			return Status::IdentityExhausted;
		}
		decltype(Storage) Candidate;
		if (!Candidate.TryResize(Capacity.ReservedBytes))
		{
			return Status::AllocationFailure;
		}
		Storage.swap(Candidate);
		bPrepared = true;
		Configuration = Config;
		return ResetQuiescent();
	}

	// Reuses the existing allocation and configuration after all producer, consumer and control operations return.
	[[nodiscard]] Status ResetQuiescent() noexcept
	{
		if (!bPrepared)
		{
			return Status::NotPrepared;
		}
		if (Exhausted())
		{
			return Status::IdentityExhausted;
		}
		ReadCursor.store(0, std::memory_order_relaxed);
		WriteState.store(0, std::memory_order_relaxed);
		++PrepareGeneration;
		return Status::Success;
	}
	void Close() noexcept { WriteState.fetch_or(ClosedBit, std::memory_order_acq_rel); }
	[[nodiscard]] Status TryPush(const FMessage& Message) noexcept
	{
		FReservation Reservation;
		const auto Result = PreparePush(Message, Reservation);
		if (Result != Status::Success)
		{
			return Result;
		}
		return PublishPush(Reservation);
	}

	// Captures a fixed consumer boundary. Messages accepted later are outside that cutoff.
	[[nodiscard]] Status CaptureCutoff(FChannelCutoff& Cutoff) const noexcept
	{
		if (!bPrepared)
		{
			return Status::NotPrepared;
		}
		Cutoff.Start = ReadCursor.load(std::memory_order_relaxed);
		const auto Published = WriteState.load(std::memory_order_acquire);
		Cutoff.End = CursorMask & Published;
		Cutoff.bClosed = Published & ClosedBit;
		Cutoff.Generation = PrepareGeneration;
		Cutoff.Identity = Identity;
		return Status::Success;
	}

	// A cutoff belongs to one generation of one lane. Reset or advancing past it invalidates it.
	[[nodiscard]] Status TryPopThrough(const FChannelCutoff& Cutoff, FMessage& Out) noexcept
	{
		if (!bPrepared)
		{
			return Status::NotPrepared;
		}
		const auto Read = ReadCursor.load(std::memory_order_relaxed);
		if (Cutoff.Generation != PrepareGeneration || Identity != Cutoff.Identity
			|| ((Read - Cutoff.Start) & CursorMask) > ((Cutoff.End - Cutoff.Start) & CursorMask))
		{
			return Status::StaleCutoff;
		}
		if (Read == Cutoff.End)
		{
			return Cutoff.IsClosed() ? Status::Closed : Status::Empty;
		}
		return TryPop(Out);
	}
	[[nodiscard]] Status TryPop(FMessage& Out) noexcept
	{
		if (!bPrepared)
		{
			return Status::NotPrepared;
		}
		const auto Read = ReadCursor.load(std::memory_order_relaxed);
		const auto Published = WriteState.load(std::memory_order_acquire);
		if (Read == (CursorMask & Published))
		{
			return Published & ClosedBit ? Status::Closed : Status::Empty;
		}
		std::memcpy(std::addressof(Out), SlotBytes(Read), sizeof Out);
		ReadCursor.store(CursorMask & (Read + 1), std::memory_order_release);
		return Status::Success;
	}
};
}
