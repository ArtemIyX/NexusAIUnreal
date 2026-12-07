#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Scheduler::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerDegradationTest, "NexusAI.Scheduler.Degradation.CadenceAndShedding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerDegradationTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;

	constexpr FSchedulerSliceId Optional = 0;
	constexpr FSchedulerSliceId Protected = 1;
	constexpr FSchedulerBudgetUnits Capacity = 5;
	constexpr FSchedulerCount RequestCount = 5;
	constexpr std::uint32_t PressureCapacity = 4'000'000'000U;
	constexpr FSchedulerPressure Entry{3'800'000'000U, PressureCapacity};
	constexpr FSchedulerPressure Recovery{3'400'000'000U, PressureCapacity};
	const std::array<FSchedulerSliceDefinition, 2> Slices{{{Protected, 2, true, {{true, 2}, {false, 1}, {false, 1}}},
		{Optional, 1, false, {{true, 1}, {false, 2}, {true, 3}}}}};
	const std::array<FSchedulerSliceBudget, 2> Budgets{{{Optional, Capacity}, {Protected, Capacity}}};
	const std::array<FSchedulerRequest, RequestCount> Requests{
		{{1, 0, Protected, EClass::Normal, 0, 1, 1, EKind::Periodic},
			{2, 1, Optional, EClass::Emergency, 0, 1, 1, EKind::Periodic},
			{3, 0, Optional, EClass::Normal, 0, 1, 1, EKind::Periodic},
			{4, 0, Optional, EClass::Background, 0, 1, 1, EKind::Periodic, FSchedulerTick{0}},
			{5, 0, Optional, EClass::Normal, 0, 1, 1, EKind::ExplicitEvent}}};

	FScheduler Scheduler;
	FSchedulerConfig Config{Slices, RequestCount};
	Config.Degradation.LevelCount = 3;
	if (!TestTrue(TEXT("Degradation configuration initializes"), Scheduler.Initialize(Config) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	FSchedulerTickInput Input{0, Requests, {Capacity, Budgets}, Entry};

	const FSchedulerTickResult First = Scheduler.PlanTick(Input, Output);
	bool bHasPassed = TestTrue(TEXT("Wide equality at entry schedules with level zero and commits level one"),
		First.Status == EStatus::Success && First.AppliedLevel == 0 && First.NextLevel == 1 && First.RunCount == 4
			&& Decisions[0].Disposition == EDecision::WaitingForCadence && Decisions[2].Disposition == EDecision::Run);
	Input.Tick = 1;
	Input.Pressure.reset();
	const FSchedulerTickResult Second = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Protected requests keep base cadence while disabled optional work follows its period"),
		Second.Status == EStatus::Success && Second.AppliedLevel == 1 && Second.NextLevel == 1 && Second.RunCount == 2
			&& Decisions[0] == FSchedulerDecision{1, EDecision::Run, {}, 1}
			&& Decisions[1] == FSchedulerDecision{2, EDecision::Run, {}, 0}
			&& Decisions[2] == FSchedulerDecision{3, EDecision::WaitingForCadence}
			&& Decisions[3] == FSchedulerDecision{4, EDecision::PolicyDeferred, FSchedulerTick{0}}
			&& Decisions[4] == FSchedulerDecision{5, EDecision::PolicyDeferred, Input.Tick});
	Input.Tick = 2;
	Input.Pressure = Entry;
	const FSchedulerTickResult Third = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Due optional work records its first eligible tick when the policy disables it"),
		Third.Status == EStatus::Success && Third.AppliedLevel == 1 && Third.NextLevel == 2 && Third.RunCount == 1
			&& Decisions[0] == FSchedulerDecision{1, EDecision::WaitingForCadence}
			&& Decisions[1] == FSchedulerDecision{2, EDecision::Run, {}, 0}
			&& Decisions[2] == FSchedulerDecision{3, EDecision::PolicyDeferred, Input.Tick}
			&& Decisions[3] == FSchedulerDecision{4, EDecision::PolicyDeferred, FSchedulerTick{0}});
	Input.Tick = 3;
	const FSchedulerTickResult Fourth = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Highest level saturates and its enabled slice allows a due period-three tick"),
		Fourth.Status == EStatus::Success && Fourth.AppliedLevel == 2 && Fourth.NextLevel == 2
			&& Decisions[2].Disposition == EDecision::Run);
	Input.Tick = 4;
	Input.Pressure = Recovery;
	const FSchedulerTickResult Fifth = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Period-three optional work waits off phase while due backlog can run"),
		Fifth.Status == EStatus::Success && Fifth.AppliedLevel == 2 && Fifth.NextLevel == 2
			&& Decisions[2] == FSchedulerDecision{3, EDecision::WaitingForCadence}
			&& Decisions[3].Disposition == EDecision::Run && Scheduler.ReadState().HeadroomStreak == 1);
	return bHasPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerHysteresisTest, "NexusAI.Scheduler.Degradation.Hysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerHysteresisTest::RunTest(const FString&)
{
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerCount Required = FSchedulerDegradationConfig::DefaultRecoveryTicks;
	constexpr FSchedulerPressure Entry{950, 1'000};
	constexpr FSchedulerPressure Recovery{850, 1'000};
	constexpr FSchedulerPressure JustAboveRecovery{851, 1'000};
	constexpr FSchedulerPressure JustBelowEntry{949, 1'000};
	FSchedulerConfig Config;
	Config.Degradation.LevelCount = 2;
	FScheduler Scheduler;
	if (!TestTrue(TEXT("Hysteresis bounds initialize"), Scheduler.Initialize(Config) == EStatus::Success))
	{
		return false;
	}

	constexpr FSchedulerDecision Sentinel{99, ESchedulerDisposition::Run, {}, 17};
	std::array<FSchedulerDecision, 1> Decisions{Sentinel};
	const FSchedulerTickOutput Output{Decisions, {}};
	FSchedulerTickInput Input{0, {}, {}, JustBelowEntry};
	bool bHasPassed = TestTrue(
		TEXT("Pressure just below entry retains level zero"), Scheduler.PlanTick(Input, Output).NextLevel == 0);
	Input = {1, {}, {}, Entry};
	bHasPassed &= TestTrue(TEXT("Entry threshold is inclusive"), Scheduler.PlanTick(Input, Output).NextLevel == 1);
	Input = {2, {}, {}, Recovery};
	bHasPassed &= TestTrue(TEXT("Exit threshold is inclusive"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 1);

	const FSchedulerState Committed = Scheduler.ReadState();
	Input = {3, {}, {}, FSchedulerPressure{1, 0}};
	bHasPassed &= TestTrue(TEXT("Rejected pressure preserves degradation state, tick and slack"),
		Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidPressure && Scheduler.ReadState() == Committed
			&& Decisions[0] == Sentinel);
	Input.Pressure.reset();
	bHasPassed &= TestTrue(TEXT("An absent sample clears the streak at the same uncommitted tick"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 0);

	Input = {4, {}, {}, Recovery};
	bHasPassed &= TestTrue(TEXT("A low sample starts a new streak"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 1);
	Input = {5, {}, {}, JustAboveRecovery};
	bHasPassed &= TestTrue(TEXT("A middle-band sample clears the streak"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 0);
	Input = {6, {}, {}, Recovery};
	bHasPassed &= TestTrue(TEXT("Recovery can restart after an interruption"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 1);
	Input = {7, {}, {}, Entry};
	bHasPassed &= TestTrue(TEXT("Overload clears the streak even at the highest level"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 0);
	Input = {8, {}, {}, Recovery};
	bHasPassed &= TestTrue(TEXT("Recovery restarts after overload"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 1);
	Input.Tick = 10;
	bHasPassed &= TestTrue(TEXT("A jump starts at one, keeping only the current low sample"),
		Scheduler.PlanTick(Input, Output).NextLevel == 1 && Scheduler.ReadState().HeadroomStreak == 1);

	for (FSchedulerCount Count = 2; Count < Required; ++Count)
	{
		++Input.Tick;
		const FSchedulerTickResult RecoveryTick = Scheduler.PlanTick(Input, Output);
		bHasPassed &= TestTrue(TEXT("The default recovery streak does not release early"),
			RecoveryTick.Status == EStatus::Success && RecoveryTick.AppliedLevel == 1 && RecoveryTick.NextLevel == 1
				&& Scheduler.ReadState().HeadroomStreak == Count);
	}
	++Input.Tick;
	const FSchedulerTickResult Final = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Thirty consecutive low samples release the next tick only"),
		Final.Status == EStatus::Success && Final.AppliedLevel == 1 && Final.NextLevel == 0
			&& Scheduler.ReadState().HeadroomStreak == 0 && Decisions[0] == Sentinel);
	return bHasPassed;
}
}

#endif
