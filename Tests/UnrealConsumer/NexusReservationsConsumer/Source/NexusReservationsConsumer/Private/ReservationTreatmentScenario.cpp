#include "ReservationTreatmentScenario.h"

#include <array>

namespace Nexus::Reservations::Tests
{
FReservationConfig FReservationTreatmentScenario::MakeConfig(
	const EReservationMode Mode, const std::uint32_t Capacity, const std::uint64_t Incarnation)
{
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.Mode = Mode;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity;
	Config.MaxLeaseTicks = ExtendedLease;
	Config.ExpiryWheelSize = 8;
	Config.WorkerCount = 2;
	Config.ScratchSlotsPerWorker = 8;
	return Config;
}

bool FReservationTreatmentScenario::CheckOccupancy(const FReservationTable& Table, const std::uint32_t Occupied)
{
	FReservationResourceState State{};
	return Table.GetResourceState(Treatment, State) == EStatus::Success && State.Occupied == Occupied
		&& State.Occupied + State.Free == State.Capacity && State.Retired == 0;
}

bool FReservationTreatmentScenario::VerifyWorkerTreatments(FReservationTable& Table)
{
	std::array<FReservationWorker, 2> Workers{};
	if (Table.BeginWorkerPhase(Workers) != EStatus::Success)
	{
		return false;
	}
	FReservationHandle Held;
	FReservationHandle Waiting;
	const bool bHasTransitions =
		Table.TryClaim({Treatment, FirstMedic, Lease, Priority, Workers[0]}, Held) == EStatus::Acquired
		&& Table.TryClaim({Treatment, SecondMedic, Lease, Priority, Workers[1]}, Waiting) == EStatus::Full
		&& Waiting == FReservationHandle{} && CheckOccupancy(Table, 1)
		&& Table.Renew({Held, FirstMedic, ExtendedLease, Workers[0]}) == EStatus::Success
		&& Table.Release({Held, FirstMedic, Workers[0]}) == EStatus::Success
		&& Table.TryClaim({Treatment, SecondMedic, Lease, Priority, Workers[1]}, Waiting) == EStatus::Acquired;
	return Table.EndWorkerPhase() == EStatus::Success && bHasTransitions;
}

bool FReservationTreatmentScenario::RunExclusive()
{
	constexpr std::uint64_t Incarnation = 301;
	constexpr std::uint64_t Start = 10;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Treatment, 1}}};
	constexpr std::array<FReservationOwner, 1> Unavailable{FirstMedic};
	FReservationTable Table;
	FReservationHandle Reclaimed{};
	FReservationWorkerStats Stats{};
	return Table.Initialize(MakeConfig(EReservationMode::Parallel, 1, Incarnation), Definitions) == EStatus::Success
		&& Table.BeginTick(Start) == EStatus::Success && VerifyWorkerTreatments(Table)
		&& Table.GetWorkerStats(0, Stats) == EStatus::Success && Stats.ScratchHighWaterSlots > 0
		&& Table.BeginTick(Start + Lease - 1) == EStatus::Success && CheckOccupancy(Table, 1)
		&& Table.BeginTick(Start + Lease) == EStatus::Success && CheckOccupancy(Table, 0)
		&& Table.TryClaim({Treatment, FirstMedic, Lease, Priority}, Reclaimed) == EStatus::Acquired
		&& Table.BeginTick(Start + Lease, Unavailable) == EStatus::Success && CheckOccupancy(Table, 0)
		&& Table.Release({Reclaimed, FirstMedic}) == EStatus::StaleHandle;
}

bool FReservationTreatmentScenario::RunShared()
{
	constexpr std::uint64_t Incarnation = 302;
	constexpr std::uint32_t Capacity = 2;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Treatment, Capacity}}};
	FReservationTable Table;
	FReservationHandle First;
	FReservationHandle Second;
	FReservationHandle Duplicate;
	FReservationHandle Recycled;
	if (Table.Initialize(MakeConfig(EReservationMode::Serial, Capacity, Incarnation), Definitions) != EStatus::Success
		|| Table.TryClaim({Treatment, FirstMedic, Lease, Priority}, First) != EStatus::Acquired
		|| Table.TryClaim({Treatment, SecondMedic, Lease, Priority}, Second) != EStatus::Acquired)
	{
		return false;
	}
	constexpr std::array<FReservationOwner, 1> Invalidated{FirstMedic};
	std::array<FReservationSlotSnapshot, Capacity> Snapshot{};
	std::size_t Written = 0;
	return Table.TryClaim({Treatment, FirstMedic, ExtendedLease, Priority + 1}, Duplicate) == EStatus::AlreadyOwned
		&& Duplicate == First && CheckOccupancy(Table, Capacity)
		&& Table.GetSnapshot(Snapshot, Written) == EStatus::Success && Written == Capacity
		&& Snapshot[0].ExpiryTick == Lease && Snapshot[0].Priority == Priority
		&& Table.BeginTick(0, Invalidated) == EStatus::Success
		&& Table.TryClaim({Treatment, RecycledMedic, Lease, Priority}, Recycled) == EStatus::Acquired
		&& Recycled.SlotIndex == First.SlotIndex && Recycled.Generation != First.Generation
		&& Table.Release({First, FirstMedic}) == EStatus::StaleHandle
		&& Table.Renew({Recycled, FirstMedic, ExtendedLease}) == EStatus::WrongOwner && CheckOccupancy(Table, Capacity)
		&& Table.AuditOwners({}) == EStatus::Success && CheckOccupancy(Table, 0);
}
}
