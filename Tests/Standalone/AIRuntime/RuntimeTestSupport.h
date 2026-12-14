#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>

namespace Nexus::AIRuntime::Tests
{
enum class ETestStatus : std::uint8_t
{
	Pending,
	Ready,
	Capacity,
	Invalid,
	Stale,
	Cancelled
};

using FOutput16 = std::array<std::uint8_t, 16>;

struct FTraceRecord
{
	std::uint64_t Tick = 0;
	std::uint64_t Endpoint = 0;
	std::uint64_t Sequence = 0;
	ETestStatus Status = ETestStatus::Pending;
	FOutput16 Output16{};
};

[[nodiscard]] inline bool EqualTrace(std::span<const FTraceRecord> Expected, std::span<const FTraceRecord> Actual) noexcept
{
	if (Expected.size() != Actual.size())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Expected.size(); ++Index)
	{
		const FTraceRecord& Left = Expected[Index];
		const FTraceRecord& Right = Actual[Index];
		if (Left.Tick != Right.Tick || Left.Endpoint != Right.Endpoint || Left.Sequence != Right.Sequence
			|| Left.Status != Right.Status || Left.Output16 != Right.Output16)
		{
			return false;
		}
	}
	return true;
}

template <std::size_t Capacity> class TTrace
{
public:
	[[nodiscard]] bool Append(const FTraceRecord& Record) noexcept
	{
		if (Count == Capacity)
		{
			return false;
		}
		Records[Count++] = Record;
		return true;
	}

	[[nodiscard]] std::span<const FTraceRecord> Get() const noexcept { return std::span{Records}.first(Count); }
	void Reset() noexcept { Count = 0; }

private:
	std::array<FTraceRecord, Capacity> Records;
	std::size_t Count = 0;
};

class FFakeTime
{
public:
	explicit FFakeTime(std::uint64_t InitialNanoseconds = 0) noexcept : Nanoseconds(InitialNanoseconds) {}

	[[nodiscard]] bool Advance(std::uint64_t ElapsedNanoseconds) noexcept
	{
		if (ElapsedNanoseconds > std::numeric_limits<std::uint64_t>::max() - Nanoseconds)
		{
			return false;
		}
		Nanoseconds += ElapsedNanoseconds;
		return true;
	}

	[[nodiscard]] std::uint64_t NowNanoseconds() const noexcept { return Nanoseconds; }

private:
	std::uint64_t Nanoseconds;
};

struct FProviderTicket
{
	std::uint32_t Slot = 0;
	std::uint64_t Generation = 0;
	std::uintptr_t Provider = 0;

	bool operator==(const FProviderTicket&) const = default;
};

struct FProviderResult
{
	std::uint64_t Revision = 0;
	FOutput16 Output16{};

	bool operator==(const FProviderResult&) const = default;
};

template <std::size_t Capacity> class TBoundedProvider
{
	static_assert(Capacity <= std::numeric_limits<std::uint32_t>::max());

public:
	TBoundedProvider() noexcept = default;
	TBoundedProvider(const TBoundedProvider&) = delete;
	TBoundedProvider& operator=(const TBoundedProvider&) = delete;
	TBoundedProvider(TBoundedProvider&&) = delete;
	TBoundedProvider& operator=(TBoundedProvider&&) = delete;

	[[nodiscard]] ETestStatus Submit(std::uint64_t Revision, std::uint64_t ReadyTick, const FOutput16& Payload,
		FProviderTicket& Out) noexcept
	{
		if (Revision == 0 || ReadyTick < CurrentTick)
		{
			return ETestStatus::Invalid;
		}
		for (std::size_t Index = 0; Index < Slots.size(); ++Index)
		{
			FSlot& Slot = Slots[Index];
			if (Slot.bOccupied || Slot.Generation == std::numeric_limits<std::uint64_t>::max())
			{
				continue;
			}
			++Slot.Generation;
			Slot.Revision = Revision;
			Slot.ReadyTick = ReadyTick;
			Slot.Payload = Payload;
			Slot.bOccupied = true;
			Slot.bCancelRequested = false;
			Slot.bCancelDrained = false;
			Out = {static_cast<std::uint32_t>(Index), Slot.Generation, reinterpret_cast<std::uintptr_t>(this)};
			return ETestStatus::Pending;
		}
		return ETestStatus::Capacity;
	}

	[[nodiscard]] ETestStatus Poll(FProviderTicket Ticket, FProviderResult& Out) noexcept
	{
		const ETestStatus Valid = Validate(Ticket);
		if (Valid != ETestStatus::Ready)
		{
			return Valid;
		}
		FSlot& Slot = Slots[Ticket.Slot];
		if (Slot.bCancelDrained)
		{
			Slot.bOccupied = false;
			return ETestStatus::Cancelled;
		}
		if (Slot.bCancelRequested || CurrentTick < Slot.ReadyTick)
		{
			return ETestStatus::Pending;
		}
		Out = {Slot.Revision, Slot.Payload};
		Slot.bOccupied = false;
		return ETestStatus::Ready;
	}

	[[nodiscard]] ETestStatus RequestCancel(FProviderTicket Ticket) noexcept
	{
		const ETestStatus Valid = Validate(Ticket);
		if (Valid != ETestStatus::Ready)
		{
			return Valid;
		}
		Slots[Ticket.Slot].bCancelRequested = true;
		return ETestStatus::Pending;
	}

	[[nodiscard]] ETestStatus Advance(std::uint64_t Tick) noexcept
	{
		if (Tick < CurrentTick)
		{
			return ETestStatus::Invalid;
		}
		CurrentTick = Tick;
		for (FSlot& Slot : Slots)
		{
			Slot.bCancelDrained |= Slot.bOccupied && Slot.bCancelRequested;
		}
		return ETestStatus::Ready;
	}

private:
	struct FSlot
	{
		std::uint64_t Generation = 0;
		std::uint64_t Revision = 0;
		std::uint64_t ReadyTick = 0;
		FOutput16 Payload{};
		bool bOccupied = false;
		bool bCancelRequested = false;
		bool bCancelDrained = false;
	};

	[[nodiscard]] ETestStatus Validate(FProviderTicket Ticket) const noexcept
	{
		if (Ticket.Generation == 0 || Ticket.Provider == 0 || Ticket.Slot >= Slots.size())
		{
			return ETestStatus::Invalid;
		}
		if (Ticket.Provider != reinterpret_cast<std::uintptr_t>(this))
		{
			return ETestStatus::Stale;
		}
		const FSlot& Slot = Slots[Ticket.Slot];
		return Slot.bOccupied && Slot.Generation == Ticket.Generation ? ETestStatus::Ready : ETestStatus::Stale;
	}

	std::array<FSlot, Capacity> Slots;
	std::uint64_t CurrentTick = 0;
};
}
