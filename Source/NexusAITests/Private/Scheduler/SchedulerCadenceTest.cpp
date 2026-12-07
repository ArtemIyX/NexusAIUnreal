#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>
#include <optional>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Scheduler::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerCadenceTest, "NexusAI.Scheduler.Cadence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerCadenceTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;

	constexpr FSchedulerSliceId FirstSlice = 1;
	constexpr FSchedulerSliceId SecondSlice = 2;
	constexpr FSchedulerSliceId EveryTickSlice = 3;
	constexpr FSchedulerSliceId NonPowerOfTwoSlice = 0;
	constexpr FSchedulerTick StaggeredPeriod = 4;
	constexpr FSchedulerTick NonPowerOfTwoPeriod = 7;
	constexpr FSchedulerBudgetUnits Capacity = 6;
	constexpr FSchedulerCount RequestCount = 7;
	constexpr FSchedulerCount SliceCount = 4;
	constexpr FSchedulerTick FinalTick = (std::numeric_limits<FSchedulerTick>::max)();
	const std::array<FSchedulerSliceDefinition, SliceCount> Slices{
		{{FirstSlice, StaggeredPeriod, false, {{true, StaggeredPeriod}}},
			{SecondSlice, StaggeredPeriod, false, {{true, StaggeredPeriod}}}, {EveryTickSlice, 1, false, {{true, 1}}},
			{NonPowerOfTwoSlice, NonPowerOfTwoPeriod, false, {{true, NonPowerOfTwoPeriod}}}}};
	const std::array<FSchedulerSliceBudget, SliceCount> Budgets{
		{{EveryTickSlice, Capacity}, {SecondSlice, Capacity}, {FirstSlice, Capacity}, {NonPowerOfTwoSlice, Capacity}}};
	std::array<FSchedulerRequest, RequestCount> Requests{{{1, 0, SecondSlice, EClass::Normal, 0, 1, 1, EKind::Periodic},
		{2, 1, SecondSlice, EClass::Normal, 0, 1, 1, EKind::Periodic},
		{3, 0, FirstSlice, EClass::Normal, 0, 1, 1, EKind::Periodic},
		{4, 0, EveryTickSlice, EClass::Normal, 0, 1, 1, EKind::Periodic},
		{5, 0, SecondSlice, EClass::Normal, 0, 1, 1, EKind::ExplicitEvent},
		{7, 1, NonPowerOfTwoSlice, EClass::Normal, 0, 1, 1, EKind::Periodic},
		{6, 0, SecondSlice, EClass::Normal, 0, 1, 1, EKind::Periodic, FSchedulerTick{0}}}};
	FScheduler Scheduler;
	if (!TestTrue(TEXT("Cadence configuration initializes"),
			Scheduler.Initialize({Slices, RequestCount}) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, SliceCount> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	FSchedulerTickInput Input{0, Requests, {Capacity, Budgets}};

	const FSchedulerTickResult AtZero = Scheduler.PlanTick(Input, Output);
	bool bHasPassed = TestTrue(TEXT("Tick zero runs period-one, explicit event and due backlog work"),
		AtZero.Status == EStatus::Success && AtZero.RunCount == 3 && Scheduler.ReadState().LastSuccessfulTick == 0
			&& Decisions[3] == FSchedulerDecision{4, EDecision::Run, {}, 0}
			&& Decisions[4] == FSchedulerDecision{5, EDecision::Run, {}, 1}
			&& Decisions[5] == FSchedulerDecision{6, EDecision::Run, {}, 2});
	bHasPassed &= TestTrue(TEXT("Waiting creates no backlog or dispatch ordinal"),
		Decisions[0] == FSchedulerDecision{1, EDecision::WaitingForCadence}
			&& Decisions[1] == FSchedulerDecision{2, EDecision::WaitingForCadence}
			&& Decisions[2] == FSchedulerDecision{3, EDecision::WaitingForCadence}
			&& Decisions[6] == FSchedulerDecision{7, EDecision::WaitingForCadence});

	Input.Tick = 1;
	const FSchedulerTickResult AtFirstPhase = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Slice one phases owner zero at tick one"),
		AtFirstPhase.Status == EStatus::Success && AtFirstPhase.RunCount == 5
			&& Decisions[2] == FSchedulerDecision{3, EDecision::Run, {}, 0}
			&& Decisions[0].Disposition == EDecision::WaitingForCadence);
	Input.Tick = 2;
	const FSchedulerTickResult AtSecondPhase = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Slice two phases the same owner at tick two"),
		AtSecondPhase.Status == EStatus::Success && AtSecondPhase.RunCount == 4
			&& Decisions[0] == FSchedulerDecision{1, EDecision::Run, {}, 0}
			&& Decisions[1].Disposition == EDecision::WaitingForCadence);

	Input.Tick = FinalTick;
	Requests.back().FirstEligibleTick = FinalTick - 1;
	const std::array<FSchedulerDecision, RequestCount> BeforeRejectedTick = Decisions;
	const std::array<FSchedulerSliceSummary, SliceCount> BeforeRejectedSummaries = Summaries;
	const FSchedulerState BeforeRejectedState = Scheduler.ReadState();
	Input.Pressure = FSchedulerPressure{1, 0};
	bHasPassed &= TestTrue(TEXT("Invalid pressure leaves a newer tick available for retry"),
		Scheduler.PlanTick(Input, Output).Status == EStatus::InvalidPressure && Decisions == BeforeRejectedTick
			&& Summaries == BeforeRejectedSummaries && Scheduler.ReadState() == BeforeRejectedState);
	Input.Pressure.reset();
	const FSchedulerTickResult AtFinalTick = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("A forward jump to the largest tick retains modulo four and modulo seven phases"),
		AtFinalTick.Status == EStatus::Success && AtFinalTick.RunCount == 5
			&& Decisions[1] == FSchedulerDecision{2, EDecision::Run, {}, 0}
			&& Decisions[6] == FSchedulerDecision{7, EDecision::Run, {}, 4}
			&& Scheduler.ReadState().LastSuccessfulTick == FinalTick);
	const std::array<FSchedulerDecision, RequestCount> LastDecisions = Decisions;
	const std::array<FSchedulerSliceSummary, SliceCount> LastSummaries = Summaries;
	const FSchedulerState Committed = Scheduler.ReadState();
	bHasPassed &= TestTrue(
		TEXT("A repeated tick rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::TickNotIncreasing);
	Input.Tick = FinalTick - 1;
	bHasPassed &= TestTrue(
		TEXT("A backward tick rejects"), Scheduler.PlanTick(Input, Output).Status == EStatus::TickNotIncreasing);
	bHasPassed &= TestTrue(TEXT("Both failures preserve prior output and tick state"),
		Decisions == LastDecisions && Summaries == LastSummaries && Scheduler.ReadState() == Committed);
	return bHasPassed;
}
}

#endif
