#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "BeliefRuntimeFixture.h"
namespace Nexus::Perception::Tests
{
using namespace AIRuntime;
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostHearingTest, "NexusAI.Beliefs.HostHearing", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsHostHearingTest::RunTest(const FString&)
{
	FBeliefRuntimeFixture Fixture; FRuntimeAudienceKey Audience; FHearingListenerKey Listener; FStimulusLogicalKey Sound;
	if (!TestTrue(TEXT("Prepare admitted Hearing, Attention and Beliefs"), Fixture.Prepare(FBeliefRuntimeFixture::Config())
		&& Fixture.Register(9, EBeliefAbsenceAuthority::None, Audience) && Fixture.Listen(Audience, Listener)
		&& Fixture.Emit(1, {2, 0, 0}, Sound) && Fixture.RefreshListener(Listener, {80, 0, 0}) && Fixture.Step(8) && Fixture.ReadFrame())) { return false; }
	TestTrue(TEXT("Hearing does not bypass the delayed cognitive lane"), Fixture.Frame().Tracks.empty());
	if (!TestTrue(TEXT("Release and commit captured sound through the runtime"), Fixture.Step(100) && Fixture.ReadFrame() && !Fixture.Frame().Tracks.empty())) { return false; }
	const auto Track = Fixture.Frame().Tracks.front().Track;
	TestTrue(TEXT("Heard belief retains acoustic sample provenance without identity"), Track.Provenance == Beliefs::EBeliefProvenance::Hearing
		&& Track.Identity == 0 && Track.LatestSampleUs < Fixture.NextSampleUs() && Track.Position.MeanM.X > 0 && Track.Position.MeanM.X < 40);
	const auto Handle = Track.Handle;
	TestTrue(TEXT("Later progress does not duplicate delivered hearing"), Fixture.Step(8) && Fixture.ReadFrame()
		&& Fixture.Frame().Tracks.size() == 1 && Fixture.Frame().Tracks.front().Track.Handle == Handle);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBeliefsHostCueLifetimeTest, "NexusAI.Beliefs.HostCueLifetime", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBeliefsHostCueLifetimeTest::RunTest(const FString&)
{
	FBeliefRuntimeFixture Fixture; FRuntimeAudienceKey Audience; FHearingListenerKey Listener; FStimulusLogicalKey Sound;
	if (!TestTrue(TEXT("Capture a pending owned hearing cue"), Fixture.Prepare(FBeliefRuntimeFixture::Config())
		&& Fixture.Register(9, EBeliefAbsenceAuthority::None, Audience) && Fixture.Listen(Audience, Listener)
		&& Fixture.Emit(1, {2, 0, 0}, Sound) && Fixture.RefreshListener(Listener, {80, 0, 0}) && Fixture.Step(8))) { return false; }
	FRuntimeAttentionCommand Cancel; Cancel.Kind = ERuntimeAttentionCommand::CancelSound; Cancel.Audience = Audience; Cancel.Sound = Sound;
	FRuntimeAttentionReply Reply;
	if (!TestTrue(TEXT("Cancel sound before cognitive delivery"), Fixture.Attention(Cancel, Reply)
		&& Reply.Disposition == ECognitionDisposition::Cancelled)) { return false; }
	TestTrue(TEXT("Cancelled payload stays closed beyond cognitive release time"), Fixture.Step(100) && Fixture.ReadFrame() && Fixture.Frame().Tracks.empty());
	FRuntimeAttentionCommand Remove; Remove.Kind = ERuntimeAttentionCommand::RemoveAudience; Remove.Audience = Audience;
	if (!TestTrue(TEXT("Retire owned receiver"), Fixture.Attention(Remove, Reply) && Reply.Disposition == ECognitionDisposition::Ready)) { return false; }
	FRuntimeAudienceKey Replacement;
	if (!TestTrue(TEXT("Reuse receives a new wire incarnation"), Fixture.Register(9, EBeliefAbsenceAuthority::None, Replacement)
		&& Replacement.Incarnation > Audience.Incarnation)) { return false; }
	Cancel.Audience = Audience;
	TestTrue(TEXT("Old-generation cancellation cannot target the replacement"), Fixture.Attention(Cancel, Reply) && Reply.Disposition == ECognitionDisposition::StaleAudience);
	return true;
}
}
#endif
