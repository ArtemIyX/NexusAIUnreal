#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "BeliefRuntimeFixture.h"
namespace Nexus::Perception::Tests
{
using namespace AIRuntime;
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostVisionTest, "NexusAI.Beliefs.HostVision", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsHostVisionTest::RunTest(const FString&)
{
	FBeliefRuntimeFixture Fixture; FRuntimeAudienceKey Audience;
	if (!TestTrue(TEXT("Admit fresh Vision beyond audience registration fence"), Fixture.Prepare(FBeliefRuntimeFixture::Config())
		&& Fixture.Register(9, EBeliefAbsenceAuthority::None, Audience) && Fixture.Observe(Audience, {30, 0, 0}) && Fixture.Frame().Tracks.size() == 1)) { return false; }
	const auto Initial = Fixture.Frame().Tracks.front().Track;
	TestTrue(TEXT("Belief owns the accepted metre-space ray sample"), Initial.State == Beliefs::EBeliefTrackState::Visible
		&& Initial.Position.MeanM.X == 30 && Initial.Identity == 0);
	TestTrue(TEXT("Omitted visibility ages into recent memory"), Fixture.Step(40) && Fixture.ReadFrame() && !Fixture.Frame().Tracks.empty()
		&& Fixture.Frame().Tracks.front().Track.State == Beliefs::EBeliefTrackState::Recent);
	TestTrue(TEXT("Visibility loss ages into Lost without confirming absence"), Fixture.Step(40) && Fixture.ReadFrame() && !Fixture.Frame().Tracks.empty()
		&& Fixture.Frame().Tracks.front().Track.State == Beliefs::EBeliefTrackState::Lost);
	TestTrue(TEXT("A fresh accepted observation reacquires the same track"), Fixture.Observe(Audience, {31, 0, 0})
		&& Fixture.Frame().Tracks.size() == 1 && Fixture.Frame().Tracks.front().Track.Handle == Initial.Handle
		&& Fixture.Frame().Tracks.front().Track.State == Beliefs::EBeliefTrackState::Visible);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostVisionIntegrityTest, "NexusAI.Beliefs.HostVisionIntegrity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsHostVisionIntegrityTest::RunTest(const FString&)
{
	FBeliefRuntimeFixture Fixture; FRuntimeAudienceKey Audience;
	if (!TestTrue(TEXT("Prepare owned Vision consumer"), Fixture.Prepare(FBeliefRuntimeFixture::Config())
		&& Fixture.Register(9, EBeliefAbsenceAuthority::None, Audience) && Fixture.Observe(Audience, {30, 0, 0}))) { return false; }
	FRuntimeAttentionCommand Remove; Remove.Kind = ERuntimeAttentionCommand::RemoveAudience; Remove.Audience = Audience;
	FRuntimeAttentionReply Removed;
	if (!TestTrue(TEXT("Retire old Vision route"), Fixture.Attention(Remove, Removed))) { return false; }
	FRuntimeAudienceKey Replacement;
	if (!TestTrue(TEXT("Replacement does not ingest existing publication"), Fixture.Register(9, EBeliefAbsenceAuthority::None, Replacement)
		&& Fixture.ReadFrame() && Fixture.Frame().Tracks.empty())) { return false; }
	FRuntimeBeliefsCommand Read; Read.Kind = ERuntimeBeliefsCommand::ReadAudience; Read.Audience = Audience;
	FRuntimeBeliefsReply Reply;
	TestTrue(TEXT("Old route is stale even when logical audience matches"), Fixture.Beliefs(Read, Reply) && Reply.Disposition == ECognitionDisposition::StaleAudience);
	TestTrue(TEXT("Fresh post-registration ray samples belong to the replacement"), Fixture.Observe(Replacement, {32, 0, 0})
		&& Fixture.Frame().Tracks.size() == 1 && Fixture.Frame().Tracks.front().Audience == Replacement);
	return true;
}
}
#endif
