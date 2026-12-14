#include "AITransport/SnapshotStore.h"
#include "SnapshotState.h"

#include <algorithm>
#include <utility>

namespace Nexus::AITransport
{
namespace
{
std::atomic_uint64_t NextPoolIdentity{1};
}

std::uint64_t FSnapshotState::AcquirePoolIdentity() noexcept
{
	std::uint64_t Candidate = NextPoolIdentity.load(std::memory_order_relaxed);
	while (Candidate != std::numeric_limits<std::uint64_t>::max())
	{
		if (NextPoolIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

FSnapshotStore::~FSnapshotStore() noexcept { Close(); }

ETransportStatus FSnapshotStore::Measure(const FSnapshotConfig& Config, FChannelCapacity& Out) noexcept
{
	if (Config.Slots == 0 || Config.MaxLeases == 0)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	const std::size_t MaxBytes = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
	if (Config.Slots > RuntimeSupport::FBuffer<FSnapshotSlot>::max_size() || Config.MaxLeases > MaxBytes - 2)
	{
		return ETransportStatus::CapacityExceeded;
	}
	const std::size_t Budget = (std::min)(Config.MaxReservedBytes, MaxBytes);
	std::size_t Total = RuntimeSupport::SharedAllocationSize<FSnapshotState>();
	if (Total > Budget || Config.Slots > (Budget - Total) / sizeof(FSnapshotSlot))
	{
		return ETransportStatus::CapacityExceeded;
	}
	Total += Config.Slots * sizeof(FSnapshotSlot);
	if (Config.MaxBytes > (Budget - Total) / Config.Slots)
	{
		return ETransportStatus::CapacityExceeded;
	}
	Total += Config.MaxBytes * Config.Slots;
	const std::atomic_uint64_t Probe{0};
	if (!Probe.is_lock_free())
	{
		return ETransportStatus::UnsupportedPlatform;
	}
	Out = {Total, Config.MaxBytes == 0 ? 2U : 3U};
	return ETransportStatus::Success;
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

bool FSnapshotStore::HasExternalReferences() const noexcept { return State && !State.IsUnique(); }

ETransportStatus FSnapshotStore::Prepare(const FSnapshotConfig& Config) noexcept
{
	if (HasExternalReferences())
	{
		return ETransportStatus::Busy;
	}
	FChannelCapacity Capacity;
	const ETransportStatus Valid = Measure(Config, Capacity);
	if (Valid != ETransportStatus::Success)
	{
		return Valid;
	}
	const std::uint64_t Identity = FSnapshotState::AcquirePoolIdentity();
	if (Identity == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FSnapshotState>();
	if (!Candidate || !Candidate->Slots.TryResize(Config.Slots)
		|| (Config.MaxBytes != 0 && !Candidate->Bytes.TryResize(Config.MaxBytes * Config.Slots)))
	{
		return ETransportStatus::AllocationFailure;
	}
	Candidate->Config = Config;
	Candidate->PoolIdentity = Identity;
	State.swap(Candidate);
	return ETransportStatus::Success;
}

ETransportStatus FSnapshotStore::PreparePublish(std::uint32_t Schema, std::uint64_t Revision,
	std::span<const std::byte> Bytes, FPublicationReservation& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	const std::uint64_t Latest = State->LatestState.load(std::memory_order_acquire);
	if ((Latest & FSnapshotState::ClosedBit) != 0)
	{
		return ETransportStatus::Closed;
	}
	if (Schema == 0 || Revision == 0 || Bytes.size() > State->Config.MaxBytes)
	{
		return ETransportStatus::InvalidPayload;
	}
	if (Revision <= State->LastRevision)
	{
		return ETransportStatus::RevisionNotIncreasing;
	}
	for (std::uint32_t Index = 0; Index < State->Config.Slots; ++Index)
	{
		std::uint64_t Expected = 0;
		FSnapshotSlot& Slot = State->Slots[Index];
		if (!Slot.Pins.compare_exchange_strong(Expected, FSnapshotState::Writing, std::memory_order_acquire, std::memory_order_relaxed))
		{
			continue;
		}
		if (!Bytes.empty())
		{
			std::copy(Bytes.begin(), Bytes.end(), State->Bytes.data() + Index * State->Config.MaxBytes);
		}
		Slot.Revision = Revision;
		Slot.Schema = Schema;
		Slot.ByteCount = Bytes.size();
		Slot.Pins.store(1, std::memory_order_release);
		Out = {Latest, Revision, Index, true};
		return ETransportStatus::Success;
	}
	return ETransportStatus::SnapshotSlotsFull;
}

ETransportStatus FSnapshotStore::CommitPublish(FPublicationReservation& Reservation) noexcept
{
	if (!Reservation.bReady)
	{
		return ETransportStatus::InvalidPayload;
	}
	Reservation.bReady = false;
	std::uint64_t Expected = Reservation.ExpectedLatest;
	if (!State->LatestState.compare_exchange_strong(Expected, static_cast<std::uint64_t>(Reservation.Slot) + 1,
		std::memory_order_release, std::memory_order_relaxed))
	{
		State->Unpin(Reservation.Slot);
		return ETransportStatus::Closed;
	}
	if (Reservation.ExpectedLatest != 0)
	{
		State->Unpin(static_cast<std::uint32_t>(Reservation.ExpectedLatest - 1));
	}
	State->LastRevision = Reservation.Revision;
	return ETransportStatus::Success;
}

ETransportStatus FSnapshotStore::TryPublish(std::uint32_t Schema, std::uint64_t Revision, std::span<const std::byte> Bytes) noexcept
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
	if ((State->LatestState.load(std::memory_order_acquire) & FSnapshotState::ClosedBit) != 0)
	{
		return ETransportStatus::Closed;
	}
	const ETransportStatus Quota = State->ReserveLease();
	if (Quota != ETransportStatus::Success)
	{
		return Quota;
	}
	const std::uint64_t Latest = State->LatestState.load(std::memory_order_acquire);
	if ((Latest & FSnapshotState::ClosedBit) != 0 || Latest == 0)
	{
		State->ReleaseLease();
		return Latest == 0 ? ETransportStatus::Empty : ETransportStatus::Closed;
	}
	const std::uint32_t Slot = static_cast<std::uint32_t>(Latest - 1);
	const ETransportStatus Pinned = State->Pin(Slot);
	if (Pinned != ETransportStatus::Success)
	{
		State->ReleaseLease();
		return Pinned;
	}
	const std::uint64_t Rechecked = State->LatestState.load(std::memory_order_acquire);
	if (Latest != Rechecked)
	{
		State->Unpin(Slot);
		State->ReleaseLease();
		return (Rechecked & FSnapshotState::ClosedBit) != 0 ? ETransportStatus::Closed : ETransportStatus::Busy;
	}
	FSnapshotLease Candidate(State, Slot);
	Out = std::move(Candidate);
	return ETransportStatus::Success;
}

void FSnapshotStore::Close() noexcept
{
	if (!State)
	{
		return;
	}
	const std::uint64_t Previous = State->LatestState.fetch_or(FSnapshotState::ClosedBit, std::memory_order_acq_rel);
	if ((Previous & FSnapshotState::ClosedBit) == 0 && Previous != 0)
	{
		State->Unpin(static_cast<std::uint32_t>(Previous - 1));
	}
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
	if (Identity == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	Close();
	State->PoolIdentity = Identity;
	State->LastRevision = 0;
	State->LatestState.store(0, std::memory_order_relaxed);
	return ETransportStatus::Success;
}
}
