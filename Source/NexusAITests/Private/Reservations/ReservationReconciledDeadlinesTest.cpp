#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationReconciledDeadlinesTest,
	"NexusAI.Reservations.Maintenance.ReconciledDeadlines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationReconciledDeadlinesTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr FReservationKey Key{2, 89};
	constexpr FReservationOwner RenewedOwner{71, 1};
	constexpr FReservationOwner ReleasedOwner{72, 1};
	constexpr FReservationOwner ReplacementOwner{72, 2};
	constexpr std::uint32_t Capacity = 2;
	constexpr std::uint64_t FirstDeadline = 3;
	constexpr std::uint64_t DiscardedDeadline = 4;
	constexpr std::uint64_t FinalRenewedDeadline = 11;
	constexpr std::uint64_t FinalReplacementDeadline = 12;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, Capacity}}};
	FReservationConfig Config;
	Config.Incarnation = 43;
	Config.Mode = EReservationMode::Parallel;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity;
	Config.WorkerCount = 1;
	Config.ScratchSlotsPerWorker = 24;
	Config.ExpiryWheelSize = 8;

	FReservationTable Table;
	FReservationHandle Renewed;
	FReservationHandle Released;
	FReservationHandle Replacement;
	std::array<FReservationWorker, 1> Workers{};
	if (!TestTrue(TEXT("Provision a stable lease and admit a worker phase"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.TryClaim({Key, RenewedOwner, FirstDeadline}, Renewed) == EStatus::Acquired
				&& Table.BeginWorkerPhase(Workers) == EStatus::Success))
	{
		return false;
	}
	const FReservationWorker Worker = Workers[0];
	bool bHasPassed = TestTrue(TEXT("Publish several versions for the same fixed slots"),
		Table.Renew({Renewed, RenewedOwner, DiscardedDeadline, Worker}) == EStatus::Success
			&& Table.Renew({Renewed, RenewedOwner, FinalRenewedDeadline, Worker}) == EStatus::Success
			&& Table.TryClaim({Key, ReleasedOwner, DiscardedDeadline, 0, Worker}, Released) == EStatus::Acquired
			&& Table.Release({Released, ReleasedOwner, Worker}) == EStatus::Success
			&& Table.TryClaim({Key, ReplacementOwner, FinalReplacementDeadline, 0, Worker}, Replacement)
				   == EStatus::Acquired
			&& Replacement.SlotIndex == Released.SlotIndex && Replacement.Generation > Released.Generation);
	FReservationResourceState State{};
	bHasPassed &=
		TestTrue(TEXT("Retain only final deadline membership when publishing versions back to stable storage"),
			Table.EndWorkerPhase() == EStatus::Success && Table.BeginTick(DiscardedDeadline) == EStatus::Success
				&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == Capacity
				&& Table.Release({Released, ReleasedOwner}) == EStatus::StaleHandle);
	bHasPassed &= TestTrue(TEXT("Each reconciled slot expires at its published absolute deadline"),
		Table.BeginTick(FinalRenewedDeadline) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 1
			&& Table.Renew({Renewed, RenewedOwner, 1}) == EStatus::StaleHandle
			&& Table.BeginTick(FinalReplacementDeadline) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Free == Capacity);
	return bHasPassed;
}
}
#endif
