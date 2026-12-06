#include "BlackboardHtnFixture.h"
#include "Htn/HtnDomain.h"
#include "Htn/HtnPlanner.h"
#include "Htn/HtnWorkspace.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardHtnIntegrationTest, "NexusAI.Blackboard.Integration.HTNSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardHtnIntegrationTest::RunTest(const FString&)
{
	using namespace HTN;
	using FFixture = FBlackboardHtnFixture;

	FFixture Fixture;
	FHtnDomain Domain;
	if (!TestTrue(TEXT("Prepare both board layouts, three boards, and the guarded HTN domain"),
			Fixture.Prepare() && Domain.Prepare(FFixture::MakeDomain()).Error == EHtnValidationError::None)
		|| !TestTrue(TEXT("Allocator publishes the squad assignment"), Fixture.PublishAssignment()))
	{
		return false;
	}

	FHtnFactMask BeforeThreat = 0;
	if (!TestTrue(TEXT("The first snapshot has the squad fact in bit 63"),
			Fixture.CaptureFacts(BeforeThreat) && BeforeThreat == FFixture::Assignment))
	{
		return false;
	}
	FHtnWorkspace Workspace{{2, 1, 1, 1}};
	std::array<FHtnPlanStep, 1> Steps{};
	std::array<FHtnMethodTraceEntry, 1> Trace{};
	const FHtnResult Before = FHtnPlanner::Plan(Domain, {FFixture::Root, BeforeThreat, {}}, Workspace, {Steps, Trace});
	bool bHasPassed = TestTrue(TEXT("The initial snapshot selects patrol"),
		Before.Status == EHtnStatus::Found && Before.StepCount == Steps.size() && Before.TraceCount == Trace.size()
			&& Steps[0].OperatorId == FFixture::Patrol && Trace[0].Method == FFixture::PatrolMethod);

	FHtnFactMask AfterThreat = 0;
	if (!TestTrue(TEXT("Perception publishes a threat to one agent and leaves the peer and squad facts intact"),
			Fixture.PublishThreat() && Fixture.CheckProducerIsolation())
		|| !TestTrue(TEXT("The next snapshot contains both the new threat and the assignment"),
			Fixture.CaptureFacts(AfterThreat) && AfterThreat == (FFixture::Threat | FFixture::Assignment)))
	{
		return false;
	}

	const FFixture::FStorage Snapshot = Fixture.SnapshotBytes();
	const FHtnResult After = FHtnPlanner::Plan(Domain, {FFixture::Root, AfterThreat, {}}, Workspace, {Steps, Trace});
	bHasPassed &= TestTrue(TEXT("The new snapshot selects investigate and speculatively clears the threat"),
		After.Status == EHtnStatus::Found && After.StepCount == Steps.size() && After.TraceCount == Trace.size()
			&& Steps[0].OperatorId == FFixture::Investigate && Trace[0].Method == FFixture::InvestigateMethod
			&& After.FinalFacts == FFixture::Assignment);

	FHtnFactMask PublishedFacts = 0;
	bHasPassed &= TestTrue(TEXT("Planning leaves all three board byte buffers and the published facts intact"),
		Fixture.SnapshotBytes() == Snapshot && Fixture.CaptureFacts(PublishedFacts) && PublishedFacts == AfterThreat);
	return bHasPassed;
}
}
#endif
