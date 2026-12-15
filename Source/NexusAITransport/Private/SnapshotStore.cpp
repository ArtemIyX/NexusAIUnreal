#include "AITransport/SnapshotStore.h"
#include "SnapshotState.h"
#include "Budget.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AITransport
{
std::uint64_t FSnapshotState::AcquirePoolIdentity() noexcept
{
	static std::atomic_uint64_t NextPoolIdentity{1};
	return Detail::Issue(NextPoolIdentity);
}
FSnapshotStore::~FSnapshotStore() noexcept
{
	Close();
}
ETransportStatus FSnapshotStore::Measure(const FSnapshotConfig& Config, FChannelCapacity& Out) noexcept
{
	if (!Config.MaxLeases || !Config.Slots)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	Detail::Budget Budget(Config.MaxReservedBytes);
	constexpr auto MaxBytes = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (static_cast<std::size_t>(Config.MaxLeases) > MaxBytes - 2
		|| static_cast<std::size_t>(Config.Slots) > RuntimeSupport::FBuffer<FSnapshotSlot>::max_size()
		|| !Budget.add(RuntimeSupport::SharedAllocationSize<FSnapshotState>())
		|| !Budget.add(sizeof(FSnapshotSlot), Config.Slots)
		|| !Budget.add(Config.MaxBytes, Config.Slots, Config.MaxBytes != 0))
	{
		return ETransportStatus::CapacityExceeded;
	}
	if (!std::atomic_uint64_t{}.is_lock_free())
	{
		return ETransportStatus::UnsupportedPlatform;
	}
	Out = Budget.cost;
	return ETransportStatus::Success;
}
bool FSnapshotStore::HasExternalReferences() const noexcept
{
	return State && !State.IsUnique();
}
ETransportStatus FSnapshotStore::Describe(FSnapshotConfig& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	Out = State->Config;
	return ETransportStatus::Success;
}
ETransportStatus FSnapshotStore::Prepare(const FSnapshotConfig& Config) noexcept
{
	if (HasExternalReferences())
	{
		return ETransportStatus::Busy;
	}
	FChannelCapacity Capacity;
	const ETransportStatus Measured = Measure(Config, Capacity);
	if (Measured != ETransportStatus::Success)
	{
		return Measured;
	}
	const std::uint64_t Identity = FSnapshotState::AcquirePoolIdentity();
	if (!Identity)
	{
		return ETransportStatus::IdentityExhausted;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FSnapshotState>();
	if (!Candidate || !Candidate->Slots.TryResize(Config.Slots)
		|| (Config.MaxBytes != 0 && !Candidate->Bytes.TryResize(Config.Slots * Config.MaxBytes)))
	{
		return ETransportStatus::AllocationFailure;
	}
	Candidate->PoolIdentity = Identity;
	Candidate->Config = Config;
	State.swap(Candidate);
	return ETransportStatus::Success;
}
ETransportStatus FSnapshotStore::ResetQuiescent() noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (HasExternalReferences())
	{
		return ETransportStatus::Busy;
	}
	const std::uint64_t Identity = FSnapshotState::AcquirePoolIdentity();
	if (!Identity)
	{
		return ETransportStatus::IdentityExhausted;
	}
	Close();
	State->PoolIdentity = Identity;
	State->LastRevision = 0;
	State->LatestState.store(0, std::memory_order_relaxed);
	return ETransportStatus::Success;
}
void FSnapshotStore::Close() noexcept
{
	if (!State)
	{
		return;
	}
	const std::uint64_t Previous = State->LatestState.fetch_or(FSnapshotState::ClosedBit, std::memory_order_acq_rel);
	if (Previous != 0 && (Previous & FSnapshotState::ClosedBit) == 0)
	{
		State->Unpin(static_cast<std::uint32_t>(Previous - 1));
	}
}
ETransportStatus FSnapshotStore::PreparePublish(std::uint32_t Schema, std::uint64_t Revision,
	std::span<const std::byte> Bytes, FPublicationReservation& Reservation) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	FSnapshotState& Pool = *State;
	const std::uint64_t Latest = Pool.LatestState.load(std::memory_order_acquire);
	if ((Latest & FSnapshotState::ClosedBit) != 0)
	{
		return ETransportStatus::Closed;
	}
	if (!Revision || !Schema || Pool.Config.MaxBytes < Bytes.size())
	{
		return ETransportStatus::InvalidPayload;
	}
	if (Pool.LastRevision >= Revision)
	{
		return ETransportStatus::RevisionNotIncreasing;
	}
	for (std::uint32_t Index = 0; Index < Pool.Config.Slots; ++Index)
	{
		FSnapshotSlot& Slot = Pool.Slots[Index];
		std::uint64_t ExpectedPins = 0;
		if (Slot.Pins.compare_exchange_strong(
				ExpectedPins, FSnapshotState::Writing, std::memory_order_acquire, std::memory_order_relaxed))
		{
			Slot.Schema = Schema;
			Slot.ByteCount = Bytes.size();
			Slot.Revision = Revision;
			if (!Bytes.empty())
			{
				std::copy(Bytes.begin(), Bytes.end(), Pool.Bytes.data() + Pool.Config.MaxBytes * Index);
			}
			Slot.Pins.store(1, std::memory_order_release);
			Reservation = {Latest, Revision, Index, true};
			return ETransportStatus::Success;
		}
	}
	return ETransportStatus::SnapshotSlotsFull;
}
ETransportStatus FSnapshotStore::CommitPublish(FPublicationReservation& Reservation) noexcept
{
	if (!std::exchange(Reservation.bReady, false))
	{
		return ETransportStatus::InvalidPayload;
	}
	std::uint64_t Expected = Reservation.ExpectedLatest;
	if (State->LatestState.compare_exchange_strong(Expected, static_cast<std::uint64_t>(Reservation.Slot) + 1,
			std::memory_order_release, std::memory_order_relaxed))
	{
		if (Expected != 0)
		{
			State->Unpin(static_cast<std::uint32_t>(Expected - 1));
		}
		State->LastRevision = Reservation.Revision;
		return ETransportStatus::Success;
	}
	State->Unpin(Reservation.Slot);
	return ETransportStatus::Closed;
}
ETransportStatus FSnapshotStore::TryPublish(
	std::uint32_t Schema, std::uint64_t Revision, std::span<const std::byte> Bytes) noexcept
{
	FPublicationReservation Reservation;
	const ETransportStatus Prepared = PreparePublish(Schema, Revision, Bytes, Reservation);
	return Prepared == ETransportStatus::Success ? CommitPublish(Reservation) : Prepared;
}
ETransportStatus FSnapshotStore::TryAcquireLatest(FSnapshotLease& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	FSnapshotState& Pool = *State;
	if (Pool.LatestState.load(std::memory_order_acquire) >= FSnapshotState::ClosedBit)
	{
		return ETransportStatus::Closed;
	}
	const ETransportStatus Quota = Pool.ReserveLease();
	if (Quota != ETransportStatus::Success)
	{
		return Quota;
	}
	const std::uint64_t Latest = Pool.LatestState.load(std::memory_order_acquire);
	if (!Latest || Latest >= FSnapshotState::ClosedBit)
	{
		Pool.ReleaseLease();
		return Latest ? ETransportStatus::Closed : ETransportStatus::Empty;
	}
	const auto Index = static_cast<std::uint32_t>(Latest - 1);
	const ETransportStatus Pinned = Pool.Pin(Index);
	if (Pinned != ETransportStatus::Success)
	{
		Pool.ReleaseLease();
		return Pinned;
	}
	const std::uint64_t Current = Pool.LatestState.load(std::memory_order_acquire);
	if (Current != Latest)
	{
		Pool.Unpin(Index);
		Pool.ReleaseLease();
		return (Current & FSnapshotState::ClosedBit) != 0 ? ETransportStatus::Closed : ETransportStatus::Busy;
	}
	Out = FSnapshotLease(State, Index);
	return ETransportStatus::Success;
}
}
