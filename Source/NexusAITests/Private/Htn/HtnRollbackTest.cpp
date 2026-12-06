#include "HtnSearchAreaFixture.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnSearchAreaTest, "NexusAI.HTN.Rollback.SearchArea",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnPendingSiblingsTest, "NexusAI.HTN.Rollback.PendingSiblings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHtnOrderingTest, "NexusAI.HTN.Ordering", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHtnSearchAreaTest::RunTest(const FString&)
{
	using FArea = FHtnSearchAreaFixture;
	FHtnDomain Domain;
	if (!TestTrue(
			TEXT("SearchArea prepares"), Domain.Prepare(FArea::MakeDefinition()).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{FArea::Capacity};
	std::array<FHtnPlanStep, 2> Steps{FArea::UnwrittenStep, FArea::UnwrittenStep};
	std::array<FHtnMethodTraceEntry, 2> Trace{FArea::UnwrittenTrace, FArea::UnwrittenTrace};
	const FHtnRequest Request{FArea::SearchArea, FArea::Arrived, {}};
	const FHtnResult Result = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	TestTrue(TEXT("SearchTogether succeeds after SplitSectors fails"),
		Result.Status == EHtnStatus::Found && Result.StepCount == 1 && Result.TraceCount == 1);
	TestEqual(TEXT("Rollback removes the reservation and restores Arrived"), Result.FinalFacts,
		FArea::Arrived | FArea::Surveyed);
	TestTrue(TEXT("Only the fallback order and method are published"),
		Steps == std::array{FArea::WinningOrder, FArea::UnwrittenStep}
			&& Trace == std::array{FArea::WinningTrace, FArea::UnwrittenTrace});
	TestTrue(TEXT("SearchArea charges each dispatch and method inspection"),
		Result.Stats == FHtnSearchStats{FArea::WinningOperations, 1, 3, 1, 1, 1});
	return true;
}

bool FHtnPendingSiblingsTest::RunTest(const FString&)
{
	constexpr FHtnFactMask Ready = 1;
	constexpr FHtnFactMask Blocked = 2;
	constexpr FHtnFactMask LeadFound = 4;
	constexpr FHtnFactMask Surveyed = 8;
	constexpr FHtnFactMask Finished = 16;
	constexpr FHtnFactMask Allowed = Ready | Blocked | LeadFound | Surveyed | Finished;
	constexpr FHtnTaskRef Root{EHtnTaskKind::Compound, 0};
	constexpr FHtnTaskRef Lead{EHtnTaskKind::Compound, 1};
	constexpr FHtnTaskRef Later{EHtnTaskKind::Compound, 2};
	constexpr FHtnTaskRef BadLead{EHtnTaskKind::Primitive, 0};
	constexpr FHtnTaskRef GoodLead{EHtnTaskKind::Primitive, 1};
	constexpr FHtnTaskRef Survey{EHtnTaskKind::Primitive, 2};
	constexpr FHtnTaskRef Finish{EHtnTaskKind::Primitive, 3};
	constexpr std::array<FHtnPrimitive, 4> Primitives{
		{{{}, {Blocked, Ready}, 10, 20}, {{Ready, Blocked | Surveyed}, {LeadFound, 0}, 11, 21},
			{{}, {Surveyed, 0}, 12, 22}, {{LeadFound | Surveyed, Blocked}, {Finished, LeadFound}, 13, 23}}};
	constexpr std::array<FHtnCompound, 3> Compounds{{{0, 1}, {1, 2}, {3, 1}}};
	constexpr std::array<FHtnMethod, 4> Methods{{{{}, 0, 0, 3}, {{}, 1, 3, 1}, {{}, 0, 4, 1}, {{}, 0, 5, 1}}};
	constexpr std::array Subtasks{Lead, Later, Finish, BadLead, GoodLead, Survey};
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Sibling rollback fixture prepares"),
			Domain.Prepare({Allowed, Primitives, Compounds, Methods, Subtasks}).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{{6, 3, 3, 3}};
	std::array<FHtnPlanStep, 3> Steps{};
	std::array<FHtnMethodTraceEntry, 3> Trace{};
	const FHtnResult Result = FHtnPlanner::Plan(Domain, {Root, Ready, {}}, Workspace, {Steps, Trace});
	TestTrue(TEXT("Failure in the last sibling returns to the earlier Lead choice"),
		Result.Status == EHtnStatus::Found && Result.Stats == FHtnSearchStats{15, 2, 6, 3, 3, 3});
	TestTrue(TEXT("Both saved siblings run after the replacement Lead method"),
		Result.StepCount == Steps.size()
			&& Steps
				   == std::array<FHtnPlanStep, 3>{
					   {{GoodLead.Index, 11, 21}, {Survey.Index, 12, 22}, {Finish.Index, 13, 23}}});
	TestTrue(TEXT("Trace keeps the root, replacement Lead, and replayed Later methods"),
		Result.TraceCount == Trace.size()
			&& Trace
				   == std::array<FHtnMethodTraceEntry, 3>{
					   {{Root.Index, 0, 1}, {Lead.Index, 2, 2}, {Later.Index, 3, 2}}});
	TestEqual(TEXT("Search restores Ready before applying the winning effects"), Result.FinalFacts,
		Ready | Surveyed | Finished);
	return true;
}

bool FHtnOrderingTest::RunTest(const FString&)
{
	constexpr FHtnFactMask Gate = FHtnFactMask{1} << 63;
	constexpr FHtnTaskRef Root{EHtnTaskKind::Compound, 0};
	constexpr FHtnTaskRef First{EHtnTaskKind::Primitive, 0};
	constexpr FHtnTaskRef Second{EHtnTaskKind::Primitive, 1};
	constexpr std::array<FHtnPrimitive, 2> Primitives{{{{}, {Gate, 0}, 10, 20}, {{}, {}, 11, 21}}};
	constexpr std::array<FHtnCompound, 1> Compounds{{{0, 4}}};
	constexpr std::array<FHtnMethod, 4> Methods{
		{{{}, 0, 0, 1}, {{}, 0, 1, 1}, {{Gate, 0}, std::numeric_limits<FHtnPriority>::max(), 1, 1},
			{{}, std::numeric_limits<FHtnPriority>::min(), 1, 1}}};
	constexpr std::array Subtasks{First, Second};
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Ordering fixture prepares"),
			Domain.Prepare({Gate, Primitives, Compounds, Methods, Subtasks}).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{{2, 1, 1, 1}};
	std::array<FHtnPlanStep, 1> Steps{};
	std::array<FHtnMethodTraceEntry, 1> Trace{};
	const FHtnRequest Request{Root, 0, {}};
	const FHtnResult Result = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	TestTrue(TEXT("A rejected higher priority guard costs one operation; declaration order breaks the tie"),
		Result.Status == EHtnStatus::Found && Result.Stats.Operations == 4 && Result.Stats.Backtracks == 0
			&& Result.FinalFacts == Gate && Steps[0] == FHtnPlanStep{First.Index, 10, 20}
			&& Trace[0] == FHtnMethodTraceEntry{Root.Index, 0, 1});

	std::array<FHtnPlanStep, 1> RepeatedSteps{};
	std::array<FHtnMethodTraceEntry, 1> RepeatedTrace{};
	const FHtnResult Repeated = FHtnPlanner::Plan(Domain, Request, Workspace, {RepeatedSteps, RepeatedTrace});
	TestTrue(TEXT("A repeated plan produces identical counts, facts, output and search stats"),
		Repeated.Status == Result.Status && Repeated.StepCount == Result.StepCount
			&& Repeated.TraceCount == Result.TraceCount && Repeated.FinalFacts == Result.FinalFacts
			&& RepeatedSteps == Steps && RepeatedTrace == Trace && Repeated.Stats == Result.Stats);

	const FHtnResult Guarded = FHtnPlanner::Plan(Domain, {Root, Gate, {}}, Workspace, {Steps, Trace});
	TestTrue(TEXT("A passing highest priority guard outranks earlier methods"),
		Guarded.Status == EHtnStatus::Found && Guarded.Stats.Operations == 3
			&& Steps[0] == FHtnPlanStep{Second.Index, 11, 21} && Trace[0].Method == 2);
	return true;
}
}

#endif
