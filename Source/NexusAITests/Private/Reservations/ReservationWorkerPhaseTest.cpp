#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationWorkerPhaseTest, "NexusAI.Reservations.Parallel.WorkerLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationWorkerPhaseTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 23;
	constexpr FReservationKey Key{1, 21};
	constexpr FReservationOwner Winner{100, 1};
	constexpr FReservationOwner Challenger{200, 1};
	constexpr std::uint32_t WorkerCount = 2;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, 1}}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.Mode = EReservationMode::Parallel;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = 1;
	Config.MaxTotalSlots = 1;
	Config.WorkerCount = WorkerCount;
	Config.ScratchSlotsPerWorker = 1;

	FReservationTable Table;
	std::array<FReservationWorker, WorkerCount> Workers{};
	if (!TestTrue(TEXT("Provision a parallel table and reject a short token span without opening a worker phase"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.BeginWorkerPhase(std::span{Workers}.first(1)) == EStatus::InsufficientOutput
				&& Workers[0] == FReservationWorker{} && Table.BeginWorkerPhase(Workers) == EStatus::Success))
	{
		return false;
	}
	const FReservationWorker OldWorker = Workers[0];
	FReservationHandle Held;
	bool bHasPassed = TestTrue(TEXT("A worker token is required to mutate during the open parallel phase"),
		Table.TryClaim({Key, Winner, 1}, Held) == EStatus::WrongPhase && Held == FReservationHandle{}
			&& Table.TryClaim({Key, Winner, 1, 0, OldWorker}, Held) == EStatus::Acquired);
	FReservationHandle Duplicate{};
	bHasPassed &= TestTrue(TEXT("A duplicate and failed renewal preserve ownership when scratch is exhausted"),
		Table.TryClaim({Key, Winner, 2, 1, OldWorker}, Duplicate) == EStatus::AlreadyOwned && Duplicate == Held
			&& Table.Renew({Held, Winner, 2, OldWorker}) == EStatus::ScratchExhausted);
	FReservationResourceState State{};
	FReservationWorkerStats Stats{};
	bHasPassed &= TestTrue(TEXT("Queries read published occupancy while statistics wait for the worker join"),
		Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 1 && State.Free == 0
			&& Table.GetWorkerStats(OldWorker.Index, Stats) == EStatus::WrongPhase);
	bHasPassed &= TestTrue(TEXT("Full claims and rejected boundary advances leave the published record intact"),
		Table.TryClaim({Key, Challenger, 1, 0, Workers[1]}, Duplicate) == EStatus::Full && Duplicate == Held
			&& Table.BeginTick(1) == EStatus::WrongPhase && Table.GetCurrentTick() == 0);
	bHasPassed &= TestTrue(TEXT("After joining, scratch statistics describe the completed phase"),
		Table.EndWorkerPhase() == EStatus::Success && Table.GetWorkerStats(OldWorker.Index, Stats) == EStatus::Success
			&& Stats.ScratchHighWaterSlots == 1 && Stats.ScratchFailures == 1);
	bHasPassed &= TestTrue(TEXT("Closing the worker phase reclaims scratch and rejects the previous worker token"),
		Table.BeginWorkerPhase(Workers) == EStatus::Success
			&& Table.Release({Held, Winner, OldWorker}) == EStatus::WrongPhase
			&& Table.Release({Held, Winner, Workers[0]}) == EStatus::Success
			&& Table.EndWorkerPhase() == EStatus::Success && Table.GetResourceState(Key, State) == EStatus::Success
			&& State.Occupied == 0 && State.Free == 1);
	return bHasPassed;
}
}
#endif
