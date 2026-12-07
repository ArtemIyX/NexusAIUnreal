#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfig.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Scheduler::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerFairnessTest, "NexusAI.Scheduler.Fairness.ProtectedAndAgedOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerFairnessTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;

	constexpr FSchedulerSliceId Optional = 1;
	constexpr FSchedulerSliceId Protected = 2;
	constexpr FSchedulerBudgetUnits Capacity = 4;
	constexpr FSchedulerTick Tick = 6;
	constexpr FSchedulerTick AgingWait = 4;
	constexpr FSchedulerCount RequestCount = 7;
	const std::array<FSchedulerSliceDefinition, 2> Slices{
		{{Optional, 1, false, {{true, 1}}}, {Protected, 1, true, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, 2> Budgets{{{Protected, Capacity}, {Optional, Capacity}}};
	const std::array<FSchedulerRequest, RequestCount> Requests{
		{{4, 0, Optional, EClass::Engaged, 100, 1, 1, EKind::ExplicitEvent, FSchedulerTick{2}},
			{7, 0, Optional, EClass::Emergency, 100, Capacity + 1, 1, EKind::ExplicitEvent, FSchedulerTick{1}},
			{3, 0, Protected, EClass::Background, 100, 1, 1, EKind::ExplicitEvent},
			{1, 0, Optional, EClass::Engaged, 100, 1, 1, EKind::ExplicitEvent},
			{6, 0, Optional, EClass::Background, -100, 1, 1, EKind::ExplicitEvent, FSchedulerTick{0}},
			{5, 0, Optional, EClass::Engaged, 100, 1, 1, EKind::ExplicitEvent, FSchedulerTick{3}},
			{2, 0, Optional, EClass::Emergency, 0, 1, 1, EKind::ExplicitEvent}}};

	FScheduler Scheduler;
	if (!TestTrue(TEXT("Fairness configuration initializes"),
			Scheduler.Initialize({Slices, RequestCount, AgingWait}) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	const FSchedulerTickResult Result =
		Scheduler.PlanTick({Tick, Requests, {Capacity, Budgets}}, {Decisions, Summaries});
	const std::array<FSchedulerDecision, RequestCount> Expected{
		{{1, EDecision::BudgetDeferred, Tick}, {2, EDecision::Run, {}, 0}, {3, EDecision::Run, {}, 1},
			{4, EDecision::Run, {}, 3}, {5, EDecision::BudgetDeferred, FSchedulerTick{3}}, {6, EDecision::Run, {}, 2},
			{7, EDecision::ProtectedBudgetShortfall, FSchedulerTick{1}}}};
	const bool bHasOrder = TestTrue(
		TEXT("Emergency and protected work precede aged backlog, with oldest aged first"), Decisions == Expected);
	const bool bHasCaps = TestTrue(
		TEXT("An oversized protected request reports shortfall and leaves capacity available"),
		Result.Status == EStatus::Success && Result.bHasProtectedShortfall && Result.RunCount == Capacity
			&& Result.AdmittedGlobalCost == Capacity && Summaries[0] == FSchedulerSliceSummary{Optional, Capacity, 3}
			&& Summaries[1] == FSchedulerSliceSummary{Protected, Capacity, 1});
	return bHasOrder && bHasCaps;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSchedulerProtectedGoldenTest, "NexusAI.Scheduler.Fairness.ProtectedGoldenCaps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSchedulerProtectedGoldenTest::RunTest(const FString&)
{
	using EClass = ESchedulerWorkClass;
	using EKind = ESchedulerDispatchKind;
	using EDecision = ESchedulerDisposition;
	using EStatus = ESchedulerStatus;
	constexpr FSchedulerSliceId SliceA = 1;
	constexpr FSchedulerSliceId SliceB = 2;
	constexpr FSchedulerBudgetUnits GlobalCapacity = 6;
	constexpr FSchedulerCount RequestCount = 3;
	const std::array<FSchedulerSliceDefinition, 2> Slices{
		{{SliceA, 1, false, {{true, 1}}}, {SliceB, 1, false, {{true, 1}}}}};
	const std::array<FSchedulerSliceBudget, 2> Budgets{{{SliceB, 3}, {SliceA, 4}}};
	const std::array<FSchedulerRequest, RequestCount> Requests{
		{{1, 0, SliceA, EClass::Engaged, 100, 2, 2, EKind::ExplicitEvent, FSchedulerTick{0}},
			{3, 0, SliceB, EClass::Normal, 0, 3, 3, EKind::ExplicitEvent},
			{2, 0, SliceA, EClass::Emergency, 0, 3, 3, EKind::ExplicitEvent}}};

	FScheduler Scheduler;
	if (!TestTrue(
			TEXT("Golden fixture initializes"), Scheduler.Initialize({Slices, RequestCount, 0}) == EStatus::Success))
	{
		return false;
	}
	std::array<FSchedulerDecision, RequestCount> Decisions{};
	std::array<FSchedulerSliceSummary, 2> Summaries{};
	const FSchedulerTickResult Result =
		Scheduler.PlanTick({1, Requests, {GlobalCapacity, Budgets}}, {Decisions, Summaries});
	return TestTrue(TEXT("Protected A work runs first, optional A defers on its cap, and B fills the global budget"),
		Result.Status == EStatus::Success && !Result.bHasProtectedShortfall && Result.RunCount == 2
			&& Result.AdmittedGlobalCost == GlobalCapacity
			&& Decisions[0] == FSchedulerDecision{1, EDecision::BudgetDeferred, FSchedulerTick{0}}
			&& Decisions[1] == FSchedulerDecision{2, EDecision::Run, {}, 0}
			&& Decisions[2] == FSchedulerDecision{3, EDecision::Run, {}, 1}
			&& Summaries[0] == FSchedulerSliceSummary{SliceA, 4, 3}
			&& Summaries[1] == FSchedulerSliceSummary{SliceB, 3, 3});
}
}

#endif
