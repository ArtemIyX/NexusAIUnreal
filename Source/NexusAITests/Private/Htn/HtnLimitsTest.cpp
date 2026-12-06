#include "HtnSearchAreaFixture.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HTN::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FHtnBudgetTest, "NexusAI.HTN.Budgets", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHtnOutputTest, "NexusAI.HTN.OutputAtomicity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FHtnLimitCases
{
public:
	static void CheckOperations(FAutomationTestBase& Test, const FHtnDomain& Domain);
	static void CheckDepthAndInvalid(FAutomationTestBase& Test, const FHtnDomain& Domain);
	static void CheckWorkspace(FAutomationTestBase& Test, const FHtnDomain& Domain);

private:
	static void CheckWorkspaceLimit(
		FAutomationTestBase& Test, const FHtnDomain& Domain, const FHtnWorkspaceLimits& Limits, EHtnLimitKind Limit);
};

void FHtnLimitCases::CheckOperations(FAutomationTestBase& Test, const FHtnDomain& Domain)
{
	using FArea = FHtnSearchAreaFixture;
	FHtnWorkspace Workspace{FArea::Capacity};
	std::array Steps{FArea::UnwrittenStep};
	std::array Trace{FArea::UnwrittenTrace};
	FHtnRequest Request{FArea::SearchArea, FArea::Arrived, {FArea::WinningOperations - 1, 2}};
	const FHtnResult Short = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("Exactly one missing operation exhausts the budget and preserves output"),
		Short.Status == EHtnStatus::BudgetExceeded && Short.Limit == EHtnLimitKind::Operations
			&& Short.Stats.Operations == Request.Limits.MaxOperations && Short.StepCount == 0 && Short.TraceCount == 0
			&& Steps[0] == FArea::UnwrittenStep && Trace[0] == FArea::UnwrittenTrace);

	Request.Limits.MaxOperations = 0;
	const FHtnResult Zero = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("A zero budget allows zero dispatches"),
		Zero.Status == EHtnStatus::BudgetExceeded && Zero.Limit == EHtnLimitKind::Operations
			&& Zero.Stats.Operations == 0 && Steps[0] == FArea::UnwrittenStep && Trace[0] == FArea::UnwrittenTrace);

	Request.Limits.MaxOperations = FArea::WinningOperations;
	const FHtnResult Exact = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("Exact operation, depth, and workspace limits permit a complete plan"),
		Exact.Status == EHtnStatus::Found && Exact.Stats.Operations == FArea::WinningOperations
			&& Steps[0] == FArea::WinningOrder && Trace[0] == FArea::WinningTrace);
}

void FHtnLimitCases::CheckDepthAndInvalid(FAutomationTestBase& Test, const FHtnDomain& Domain)
{
	using FArea = FHtnSearchAreaFixture;
	FHtnWorkspace Workspace{FArea::Capacity};
	std::array Steps{FArea::UnwrittenStep};
	std::array Trace{FArea::UnwrittenTrace};
	constexpr std::array BadRequests{FHtnRequest{FArea::SearchArea, 0, {HtnDefaultMaxOperations, 0}},
		FHtnRequest{FArea::SearchArea, 0, {HtnDefaultMaxOperations, HtnHardMaxDepth + 1}},
		FHtnRequest{FArea::SearchArea, ~FArea::AllowedFacts, {}},
		FHtnRequest{{EHtnTaskKind::Compound, InvalidHtnIndex}, 0, {}},
		FHtnRequest{{static_cast<EHtnTaskKind>(255), 0}, 0, {}}};
	for (const FHtnRequest& Request : BadRequests)
	{
		const FHtnResult Invalid = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
		Test.TestTrue(TEXT("Invalid request preserves output"),
			Invalid.Status == EHtnStatus::InvalidRequest && Invalid.Stats.Operations == 0
				&& Steps[0] == FArea::UnwrittenStep && Trace[0] == FArea::UnwrittenTrace);
	}

	const FHtnRequest Request{FArea::SearchArea, FArea::Arrived, {HtnDefaultMaxOperations, 1}};
	const FHtnResult Shallow = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("Depth one includes the root but excludes its first subtask"),
		Shallow.Status == EHtnStatus::BudgetExceeded && Shallow.Limit == EHtnLimitKind::Depth
			&& Shallow.Stats.Operations == 2 && Steps[0] == FArea::UnwrittenStep && Trace[0] == FArea::UnwrittenTrace);

	const FHtnResult NoPlan =
		FHtnPlanner::Plan(Domain, {FArea::SearchSector, FArea::Arrived, {}}, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("An unsatisfied primitive root exhausts the legal search"),
		NoPlan.Status == EHtnStatus::NoPlan && NoPlan.Limit == EHtnLimitKind::None && NoPlan.Stats.Operations == 1
			&& Steps[0] == FArea::UnwrittenStep && Trace[0] == FArea::UnwrittenTrace);

	const FHtnResult Reused =
		FHtnPlanner::Plan(Domain, {FArea::SearchArea, FArea::Arrived, {}}, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("The workspace is reusable after rejected requests, depth exhaustion, and no plan"),
		Reused.Status == EHtnStatus::Found && Steps[0] == FArea::WinningOrder && Trace[0] == FArea::WinningTrace);
}

void FHtnLimitCases::CheckWorkspaceLimit(
	FAutomationTestBase& Test, const FHtnDomain& Domain, const FHtnWorkspaceLimits& Limits, const EHtnLimitKind Limit)
{
	using FArea = FHtnSearchAreaFixture;
	FHtnWorkspace Workspace{Limits};
	std::array Steps{FArea::UnwrittenStep};
	std::array Trace{FArea::UnwrittenTrace};
	const FHtnResult Result =
		FHtnPlanner::Plan(Domain, {FArea::SearchArea, FArea::Arrived, {}}, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("Each undersized scratch buffer is diagnosed and preserves output"),
		Result.Status == EHtnStatus::WorkspaceTooSmall && Result.Limit == Limit && Steps[0] == FArea::UnwrittenStep
			&& Trace[0] == FArea::UnwrittenTrace);
	Test.TestTrue(TEXT("High-water counters stay within provisioned storage"),
		Result.Stats.PeakAgendaNodes <= Limits.AgendaNodes && Result.Stats.PeakChoices <= Limits.Choices
			&& Result.Stats.PeakSteps <= Limits.Steps && Result.Stats.PeakTraceEntries <= Limits.TraceEntries);

	const FHtnTaskRef ReuseRoot = Limits.Steps == 0 ? FArea::WaitOnSite : FArea::SearchTogether;
	const FHtnResult Reused = FHtnPlanner::Plan(Domain, {ReuseRoot, FArea::Arrived, {}}, Workspace, {Steps, Trace});
	Test.TestTrue(TEXT("Smaller search reuses workspace after exhaustion"), Reused.Status == EHtnStatus::Found);
}

void FHtnLimitCases::CheckWorkspace(FAutomationTestBase& Test, const FHtnDomain& Domain)
{
	CheckWorkspaceLimit(Test, Domain, {2, 1, 1, 1}, EHtnLimitKind::AgendaNodes);
	CheckWorkspaceLimit(Test, Domain, {3, 0, 1, 1}, EHtnLimitKind::Choices);
	CheckWorkspaceLimit(Test, Domain, {3, 1, 0, 1}, EHtnLimitKind::Steps);
	CheckWorkspaceLimit(Test, Domain, {3, 1, 1, 0}, EHtnLimitKind::TraceEntries);
}

bool FHtnBudgetTest::RunTest(const FString&)
{
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Budget fixture prepares"),
			Domain.Prepare(FHtnSearchAreaFixture::MakeDefinition()).Error == EHtnValidationError::None))
	{
		return false;
	}
	FHtnLimitCases::CheckOperations(*this, Domain);
	FHtnLimitCases::CheckDepthAndInvalid(*this, Domain);
	FHtnLimitCases::CheckWorkspace(*this, Domain);
	return true;
}

bool FHtnOutputTest::RunTest(const FString&)
{
	using FArea = FHtnSearchAreaFixture;
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Output fixture prepares"),
			Domain.Prepare(FArea::MakeDefinition()).Error == EHtnValidationError::None))
	{
		return false;
	}

	FHtnWorkspace Workspace{FArea::Capacity};
	std::array Steps{FArea::UnwrittenStep};
	std::array Trace{FArea::UnwrittenTrace};
	const FHtnRequest Request{FArea::SearchArea, FArea::Arrived, {}};
	const std::array<FHtnPlanOutput, 2> ShortOutputs{{{{}, Trace}, {Steps, {}}}};
	for (const FHtnPlanOutput& Output : ShortOutputs)
	{
		const FHtnResult Result = FHtnPlanner::Plan(Domain, Request, Workspace, Output);
		TestTrue(TEXT("Insufficient order or trace output reports both counts and preserves both buffers"),
			Result.Status == EHtnStatus::OutputTooSmall && Result.Limit == EHtnLimitKind::Output
				&& Result.StepCount == 1 && Result.TraceCount == 1 && Steps[0] == FArea::UnwrittenStep
				&& Trace[0] == FArea::UnwrittenTrace);
	}

	const FHtnResult Reused = FHtnPlanner::Plan(Domain, Request, Workspace, {Steps, Trace});
	TestTrue(TEXT("Workspace is reusable with both outputs provisioned"),
		Reused.Status == EHtnStatus::Found && Steps[0] == FArea::WinningOrder && Trace[0] == FArea::WinningTrace);

	const FHtnResult Empty = FHtnPlanner::Plan(Domain, {FArea::WaitOnSite, FArea::Arrived, {}}, Workspace, {{}, Trace});
	TestTrue(TEXT("A matching empty method is a successful zero-length plan"),
		Empty.Status == EHtnStatus::Found && Empty.StepCount == 0 && Empty.TraceCount == 1
			&& Empty.FinalFacts == FArea::Arrived
			&& Trace[0] == FHtnMethodTraceEntry{FArea::WaitOnSite.Index, FArea::WaitOnSiteMethod, 1});
	return true;
}
}

#endif
