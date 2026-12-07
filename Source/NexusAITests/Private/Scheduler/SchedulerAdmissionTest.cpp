#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <limits>
#include <optional>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Scheduler::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerAdmissionTest, "NexusAI.Scheduler.Admission.CapacityAndPermutation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerAdmissionTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerSliceId SliceA = 10;
	constexpr FSchedulerSliceId SliceB = 20;
	constexpr FSchedulerBudgetUnits GlobalCapacity = 6;
	constexpr FSchedulerCount RequestCount = 3;
	constexpr FSchedulerCount SliceCount = 2;
	constexpr FSchedulerDecision ExtraDecision{99, EDecision::Run, {}, 5};
	constexpr FSchedulerSliceSummary ExtraSummary{99, 5, 5};

	const std::array<FSchedulerSliceDefinition, SliceCount> Slices{
		{{SliceB, 1, false, {{true, 1}}}, {SliceA, 1, false, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, SliceCount> Budgets{{{SliceB, 3}, {SliceA, 4}}};
	std::array<FSchedulerRequest, RequestCount> Requests{
		{{10, 0, SliceA, EClass::Normal, 9, 2, 2, EKind::ExplicitEvent},
			{30, 0, SliceB, EClass::Normal, 0, 3, 3, EKind::ExplicitEvent},
			{20, 0, SliceA, EClass::Engaged, 0, 3, 3, EKind::ExplicitEvent}}};

	FScheduler Scheduler;
	FScheduler Replay;
	if (!TestTrue(TEXT("Both equivalent configurations initialize"),
			Scheduler.Initialize({Slices, RequestCount}) == EStatus::Success
				&& Replay.Initialize({Slices, RequestCount}) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount + 1> Decisions{{{}, {}, {}, ExtraDecision}};
	std::array<FSchedulerSliceSummary, SliceCount + 1> Summaries{{{}, {}, ExtraSummary}};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	const FSchedulerTickInput Input{0, Requests, {GlobalCapacity, Budgets}};
	const FSchedulerTickResult Result = Scheduler.PlanTick(Input, Output);

	bool bHasPassed = TestTrue(TEXT("A cannot fit its second job, and B consumes the remaining global budget"),
		Result.Status == EStatus::Success && Result.AdmittedGlobalCost == GlobalCapacity && Result.RunCount == 2
			&& Result.DecisionCount == RequestCount && Result.SliceSummaryCount == SliceCount
			&& !Result.bHasProtectedShortfall
			&& Decisions[0] == FSchedulerDecision{10, EDecision::BudgetDeferred, FSchedulerTick{0}}
			&& Decisions[1] == FSchedulerDecision{20, EDecision::Run, {}, 0}
			&& Decisions[2] == FSchedulerDecision{30, EDecision::Run, {}, 1});
	bHasPassed &= TestTrue(TEXT("Slice summaries are canonical and unused capacity is untouched"),
		Summaries[0] == FSchedulerSliceSummary{SliceA, 4, 3} && Summaries[1] == FSchedulerSliceSummary{SliceB, 3, 3}
			&& Decisions.back() == ExtraDecision && Summaries.back() == ExtraSummary);
	bHasPassed &= TestTrue(TEXT("Planning leaves the source requests in caller order"),
		Requests[0].WorkId == 10 && Requests[1].WorkId == 30 && Requests[2].WorkId == 20);

	std::reverse(Requests.begin(), Requests.end());
	std::array<FSchedulerDecision, RequestCount + 1> ReplayDecisions{{{}, {}, {}, ExtraDecision}};
	std::array<FSchedulerSliceSummary, SliceCount + 1> ReplaySummaries{{{}, {}, ExtraSummary}};
	const FSchedulerTickResult Replayed = Replay.PlanTick(Input, {ReplayDecisions, ReplaySummaries});
	bHasPassed &= TestTrue(TEXT("Permuting requests leaves the result, work order, and summaries unchanged"),
		Replayed == Result && ReplayDecisions == Decisions && ReplaySummaries == Summaries
			&& Replay.ReadState() == Scheduler.ReadState());
	return bHasPassed;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerHardCapsTest, "NexusAI.Scheduler.Admission.HardCaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerHardCapsTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerSliceId SliceA = 1;
	constexpr FSchedulerSliceId SliceB = 2;
	constexpr FSchedulerCount RequestCount = 4;
	constexpr FSchedulerCount SliceCount = 2;
	constexpr FSchedulerBudgetUnits Maximum = (std::numeric_limits<FSchedulerBudgetUnits>::max)();
	constexpr FSchedulerBudgetUnits AlmostFull = Maximum - 1;
	constexpr FSchedulerPriority High = 5;
	constexpr FSchedulerPriority Medium = 2;
	constexpr FSchedulerPriority Highest = 100;
	const std::array<FSchedulerSliceDefinition, SliceCount> Slices{
		{{SliceA, 1, false, {{true, 1}}}, {SliceB, 1, false, {{true, 1}}}}};
	std::array<FSchedulerSliceBudget, SliceCount> Budgets{{{SliceA, Maximum}, {SliceB, 1}}};
	const std::array<FSchedulerRequest, RequestCount> Requests{
		{{40, 0, SliceA, EClass::Engaged, High, AlmostFull, AlmostFull, EKind::ExplicitEvent},
			{10, 0, SliceA, EClass::Engaged, High, AlmostFull, AlmostFull, EKind::ExplicitEvent},
			{5, 0, SliceA, EClass::Engaged, Medium, 1, 1, EKind::ExplicitEvent},
			{1, 0, SliceB, EClass::Normal, Highest, 1, 1, EKind::ExplicitEvent}}};

	FScheduler Scheduler;
	if (!TestTrue(TEXT("Hard cap configuration initializes"),
			Scheduler.Initialize({Slices, RequestCount}) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, SliceCount> Summaries{};
	const FSchedulerTickOutput Output{Decisions, Summaries};
	FSchedulerTickInput Input{0, Requests, {Maximum, Budgets}};

	const FSchedulerTickResult AtMaximum = Scheduler.PlanTick(Input, Output);
	bool bHasPassed = TestTrue(TEXT("Class, priority and ascending ID break ties before exact maximum charge"),
		AtMaximum.Status == EStatus::Success && AtMaximum.RunCount == 2 && AtMaximum.AdmittedGlobalCost == Maximum
			&& Summaries[0].AdmittedCost == Maximum && Summaries[1].AdmittedCost == 0
			&& Decisions[0].Disposition == EDecision::BudgetDeferred && Decisions[1].RunOrdinal == 1
			&& Decisions[2].RunOrdinal == 0 && Decisions[3].Disposition == EDecision::BudgetDeferred);

	Input.Tick = 1;
	Input.Budget.GlobalCapacity = 0;
	const FSchedulerTickResult GlobalZero = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Zero global capacity blocks admission despite free slice budgets"),
		GlobalZero.Status == EStatus::Success && GlobalZero.RunCount == 0 && GlobalZero.AdmittedGlobalCost == 0
			&& Decisions[0].Disposition == EDecision::BudgetDeferred && Decisions[0].FirstEligibleTick == Input.Tick);
	Input.Tick = 2;
	Input.Budget.GlobalCapacity = Maximum;
	Budgets[0].Capacity = 0;
	Budgets[1].Capacity = 0;
	const FSchedulerTickResult SliceZero = Scheduler.PlanTick(Input, Output);
	bHasPassed &= TestTrue(TEXT("Zero slice capacity blocks admission despite free global budget"),
		SliceZero.Status == EStatus::Success && SliceZero.RunCount == 0 && SliceZero.AdmittedGlobalCost == 0
			&& Summaries[0].AdmittedCost == 0 && Summaries[1].AdmittedCost == 0);
	return bHasPassed;
}
}

#endif
