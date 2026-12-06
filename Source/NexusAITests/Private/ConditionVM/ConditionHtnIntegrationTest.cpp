#include "ConditionHtnFixture.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionHtnIntegrationTest, "NexusAI.ConditionVM.Integration.HTNSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionHtnIntegrationTest::RunTest(const FString&)
{
	using namespace HTN;
	using FFixture = FConditionHtnFixture;
	constexpr float InitialScore = 20.0F;
	constexpr float ChangedScore = 6.0F;
	FFixture Fixture;
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Prepare and bind real Agent and Squad boards, VM programs, and guarded HTN domain"),
			Fixture.Prepare() && Domain.Prepare(FFixture::MakeDomain()).Error == EHtnValidationError::None)
		|| !TestTrue(TEXT("The allocator publishes the squad assignment and scale"), Fixture.PublishAssignment()))
	{
		return false;
	}

	FHtnFactMask Facts = FFixture::Baseline;
	const FFixture::FStorage Initial = Fixture.SnapshotBytes();
	if (!TestTrue(TEXT("Initial Bool guard is false and both agents use the published squad scale"),
			Fixture.CaptureFacts(Facts) && Facts == FFixture::Baseline
				&& Fixture.CheckScores(InitialScore, InitialScore) && Fixture.SnapshotBytes() == Initial))
	{
		return false;
	}

	FHtnWorkspace Workspace{{2, 1, 1, 1}};
	std::array<FHtnPlanStep, 1> Steps{};
	std::array<FHtnMethodTraceEntry, 1> Trace{};
	const FHtnResult Before = FHtnPlanner::Plan(Domain, {FFixture::Root, Facts, {}}, Workspace, {Steps, Trace});
	bool bHasPassed = TestTrue(TEXT("The first fact snapshot selects patrol and planning preserves the boards"),
		Before.Status == EHtnStatus::Found && Before.StepCount == Steps.size() && Before.TraceCount == Trace.size()
			&& Steps[0].OperatorId == FFixture::Patrol && Trace[0].Method == FFixture::PatrolMethod
			&& Fixture.SnapshotBytes() == Initial);
	if (!TestTrue(TEXT("Perception publishes a threat to the selected agent"), Fixture.PublishThreat()))
	{
		return false;
	}

	const FFixture::FStorage Published = Fixture.SnapshotBytes();
	if (!TestTrue(
			TEXT("Only the selected agent changes and its new Bool and Float32 results survive read-only evaluation"),
			Published[FFixture::PeerIndex] == Initial[FFixture::PeerIndex]
				&& Published[FFixture::SquadIndex] == Initial[FFixture::SquadIndex] && Fixture.CaptureFacts(Facts)
				&& Facts == (FFixture::Baseline | FFixture::Decision) && Fixture.CheckScores(ChangedScore, InitialScore)
				&& Fixture.SnapshotBytes() == Published))
	{
		return false;
	}

	const FHtnResult After = FHtnPlanner::Plan(Domain, {FFixture::Root, Facts, {}}, Workspace, {Steps, Trace});
	bHasPassed &= TestTrue(TEXT("The new snapshot selects investigate and speculatively clears the decision fact"),
		After.Status == EHtnStatus::Found && After.StepCount == Steps.size() && After.TraceCount == Trace.size()
			&& Steps[0].OperatorId == FFixture::Investigate && Trace[0].Method == FFixture::InvestigateMethod
			&& After.FinalFacts == FFixture::Baseline);
	FHtnFactMask PublishedFacts = FFixture::Baseline;
	bHasPassed &= TestTrue(TEXT("The planner cannot change producer bytes or the next VM decision"),
		Fixture.SnapshotBytes() == Published && Fixture.CaptureFacts(PublishedFacts) && PublishedFacts == Facts);
	return bHasPassed;
}
}
#endif
