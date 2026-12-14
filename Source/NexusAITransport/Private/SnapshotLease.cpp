#include "SnapshotState.h"

#include <utility>

namespace Nexus::AITransport
{
namespace
{
template <std::memory_order LoadOrder, std::memory_order SuccessOrder>
ETransportStatus TryIncrementCounter(
	std::atomic_uint64_t& Counter, std::uint64_t Minimum, std::uint64_t Limit, ETransportStatus LimitStatus) noexcept
{
	std::uint64_t Count = Counter.load(LoadOrder);
	for (std::uint32_t Attempts = FSnapshotState::MaxCasAttempts; Attempts; --Attempts)
	{
		if (Count < Minimum || Count >= Limit)
		{
			return LimitStatus;
		}
		if (Counter.compare_exchange_strong(Count, Count + 1, SuccessOrder, std::memory_order_relaxed))
		{
			return ETransportStatus::Success;
		}
	}
	return ETransportStatus::Busy;
}
}

// The pin acquires published bytes. The quota counts leases independently of published slot metadata.
ETransportStatus FSnapshotState::Pin(std::uint32_t Index) noexcept
{
	return TryIncrementCounter<std::memory_order_acquire, std::memory_order_acquire>(
		Slots[Index].Pins, 1, Writing, ETransportStatus::Busy);
}
ETransportStatus FSnapshotState::ReserveLease() noexcept
{
	return TryIncrementCounter<std::memory_order_relaxed, std::memory_order_acq_rel>(
		LeaseCount, 0, Config.MaxLeases, ETransportStatus::LeaseLimit);
}
FSnapshotLease::FSnapshotLease(RuntimeSupport::TShared<FSnapshotState> InState, std::uint32_t InSlot) noexcept
	: State(std::move(InState))
	, Slot(InSlot)
{
}
FSnapshotLease::FSnapshotLease(FSnapshotLease&& Other) noexcept
	: FSnapshotLease(std::move(Other.State), std::exchange(Other.Slot, 0))
{
}
FSnapshotLease& FSnapshotLease::operator=(FSnapshotLease&& Other) noexcept
{
	if (this != &Other)
	{
		State.swap(Other.State);
		std::swap(Slot, Other.Slot);
		Other.Reset();
	}
	return *this;
}
FSnapshotLease::~FSnapshotLease() noexcept
{
	Reset();
}
void FSnapshotLease::Reset() noexcept
{
	if (!State)
	{
		return;
	}
	State->Unpin(std::exchange(Slot, 0));
	State->ReleaseLease();
	State.reset();
}
bool FSnapshotLease::IsValid() const noexcept
{
	return State.get() != nullptr;
}
std::uint32_t FSnapshotLease::GetSchema() const noexcept
{
	if (!State)
	{
		return 0;
	}
	return State->Slots[Slot].Schema;
}
std::span<const std::byte> FSnapshotLease::GetBytes() const noexcept
{
	if (!State)
	{
		return {};
	}
	return State->ReadBytes(Slot);
}
FSnapshotKey FSnapshotLease::GetKey() const noexcept
{
	if (!State)
	{
		return {};
	}
	return {State->PoolIdentity, State->Slots[Slot].Revision, Slot};
}
ETransportStatus FSnapshotLease::TryClone(FSnapshotLease& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (&Out == this)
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
	Out = FSnapshotLease(State, Slot);
	return ETransportStatus::Success;
}
}
