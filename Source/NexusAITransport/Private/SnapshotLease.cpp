#include "AITransport/SnapshotStore.h"
#include "SnapshotState.h"

#include <utility>

namespace Nexus::AITransport
{
ETransportStatus FSnapshotState::ReserveLease() noexcept
{
	std::uint64_t Count = LeaseCount.load(std::memory_order_relaxed);
	for (std::uint32_t Attempt = 0; Attempt < MaxCasAttempts; ++Attempt)
	{
		if (Count >= Config.MaxLeases)
		{
			return ETransportStatus::LeaseLimit;
		}
		if (LeaseCount.compare_exchange_strong(Count, Count + 1, std::memory_order_acq_rel, std::memory_order_relaxed))
		{
			return ETransportStatus::Success;
		}
	}
	return ETransportStatus::Busy;
}

void FSnapshotState::ReleaseLease() noexcept { LeaseCount.fetch_sub(1, std::memory_order_release); }

ETransportStatus FSnapshotState::Pin(std::uint32_t Index) noexcept
{
	std::uint64_t Pins = Slots[Index].Pins.load(std::memory_order_acquire);
	for (std::uint32_t Attempt = 0; Attempt < MaxCasAttempts; ++Attempt)
	{
		if (Pins == 0 || Pins == Writing)
		{
			return ETransportStatus::Busy;
		}
		if (Slots[Index].Pins.compare_exchange_strong(Pins, Pins + 1, std::memory_order_acquire, std::memory_order_relaxed))
		{
			return ETransportStatus::Success;
		}
	}
	return ETransportStatus::Busy;
}

void FSnapshotState::Unpin(std::uint32_t Index) noexcept { Slots[Index].Pins.fetch_sub(1, std::memory_order_acq_rel); }

std::span<const std::byte> FSnapshotState::ReadBytes(std::uint32_t Index) const noexcept
{
	const std::size_t Count = Slots[Index].ByteCount;
	return Count == 0 ? std::span<const std::byte>{} : std::span<const std::byte>{Bytes.data() + Index * Config.MaxBytes, Count};
}

FSnapshotLease::FSnapshotLease(RuntimeSupport::TShared<FSnapshotState> InState, std::uint32_t InSlot) noexcept
	: State(std::move(InState)), Slot(InSlot) {}
FSnapshotLease::~FSnapshotLease() noexcept { Reset(); }
FSnapshotLease::FSnapshotLease(FSnapshotLease&& Other) noexcept : State(std::move(Other.State)), Slot(Other.Slot) { Other.Slot = 0; }

FSnapshotLease& FSnapshotLease::operator=(FSnapshotLease&& Other) noexcept
{
	if (this != &Other)
	{
		Reset();
		State = std::move(Other.State);
		Slot = Other.Slot;
		Other.Slot = 0;
	}
	return *this;
}

bool FSnapshotLease::IsValid() const noexcept { return static_cast<bool>(State); }
FSnapshotKey FSnapshotLease::GetKey() const noexcept { return State ? FSnapshotKey{State->PoolIdentity, State->Slots[Slot].Revision, Slot} : FSnapshotKey{}; }
std::uint32_t FSnapshotLease::GetSchema() const noexcept { return State ? State->Slots[Slot].Schema : 0; }
std::span<const std::byte> FSnapshotLease::GetBytes() const noexcept { return State ? State->ReadBytes(Slot) : std::span<const std::byte>{}; }

ETransportStatus FSnapshotLease::TryClone(FSnapshotLease& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (this == &Out)
	{
		return ETransportStatus::Success;
	}
	const ETransportStatus Quota = State->ReserveLease();
	if (Quota != ETransportStatus::Success)
	{
		return Quota;
	}
	const ETransportStatus Pinned = State->Pin(Slot);
	if (Pinned != ETransportStatus::Success)
	{
		State->ReleaseLease();
		return Pinned;
	}
	FSnapshotLease Candidate(State, Slot);
	Out = std::move(Candidate);
	return ETransportStatus::Success;
}

void FSnapshotLease::Reset() noexcept
{
	if (State)
	{
		State->Unpin(Slot);
		State->ReleaseLease();
		State.reset();
		Slot = 0;
	}
}
}
