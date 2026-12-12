#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityFixtureVerification.h"
#include "UtilityWorldFixture.h"
#include "Utility/UtilityEditorSession.h"

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorRetiredCaptureTest, "NexusAI.Utility.Editor.RetiredCapture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorRetiredCaptureTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	UNexusUtilityProfile& Profile = *NewObject<UNexusUtilityProfile>();
	FFixture::AuthorProfile(Profile);
	Profile.Options[0].CooldownTicks = 10000;
	FUtilityWorldFixture World;
	if (!TestFalse(TEXT("Initial profile publishes"), static_cast<bool>(Profile.RecookAuthoring()))
		|| !TestTrue(TEXT("World starts"), World.Start()))
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = World.Spawn(Profile, true);
	if (!TestNotNull(TEXT("Agent registers"), Agent))
	{
		return false;
	}
	if (!TestTrue(TEXT("Agent registration completes asynchronously"), World.AwaitRegistered(*Agent)))
	{
		return false;
	}
	Agent->WakeUtility();
	if (!TestTrue(TEXT("Initial admitted decision arrives through endpoints"), World.AwaitEvaluation(*Agent, 0, 0, FFixture::Heal)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Initial active option is Heal"), Agent->GetUtilityObservation().Choice.Identity.Option == FFixture::Heal))
	{
		return false;
	}
	const std::uint64_t BeforeComplete = Agent->GetUtilityObservation().EvaluationCount;
	Agent->CompleteUtilityOption();
	if (!TestTrue(TEXT("Completion reaches the runtime"), World.AwaitEvaluation(*Agent, BeforeComplete, 0, FFixture::Rest)))
	{
		return false;
	}
	if (!TestTrue(TEXT("Rest becomes active while Heal is cooling down"),
		Agent->GetUtilityObservation().Choice.Identity.Option == FFixture::Rest))
	{
		return false;
	}

	Profile.Options[0].CooldownTicks = 0;
	if (!TestFalse(TEXT("Recook disables future Heal cooldowns"), static_cast<bool>(Profile.RecookAuthoring()))
		|| !TestTrue(TEXT("Record with Heal's existing deadline"), World.ArmCaptureOnRevision(*Agent)))
	{
		return false;
	}
	Agent->WakeUtility();
	if (!TestTrue(TEXT("Capture completes through endpoint I/O"), World.AwaitCapture(*Agent)))
	{
		return false;
	}
	FUtilityEditorSession Session;
	FNexusUtilityDecisionFixture Draft;
	Draft.Id = 1;
	if (!TestTrue(TEXT("Editable projection preserves a surviving option's captured deadline"),
		Session.Freeze(*Agent) && Session.CopyFrozenInputs(Draft) && Draft.Cooldowns.Num() == 1
		&& Session.GetFrozen().CooldownCount == 1 && Draft.Cooldowns[0].OptionId == FFixture::Heal
		&& Draft.Cooldowns[0].UntilTick > Draft.Tick
		&& static_cast<FUtilityTick>(Draft.Cooldowns[0].UntilTick) == Session.GetFrozen().Cooldowns[0].Until))
	{
		return false;
	}
	const FUtilityEditorPreview CooldownReplay = Session.Replay();
	const FUtilityEditorPreview CooldownPreview = Session.Preview(Profile, Draft);
	TestTrue(TEXT("The retained deadline gates Heal in exact replay and untouched editable preview"),
		CooldownReplay.Fixture.Outcome == EUtilityFixtureOutcome::Passed && CooldownReplay.Fixture.Decision.Evaluation.Selection
		&& CooldownPreview.Fixture.Outcome == EUtilityFixtureOutcome::Passed && CooldownPreview.Fixture.Decision.Evaluation.Selection
		&& CooldownReplay.Fixture.Decision.Evaluation.Selection->Key == CooldownPreview.Fixture.Decision.Evaluation.Selection->Key
		&& CooldownPreview.Fixture.Decision.Evaluation.Selection->Key.OptionId == FFixture::Rest);
	Draft.ExpectedWinner.OptionId = FFixture::Rest;
	TestTrue(TEXT("CI fixtures still reject a cooldown when its authored duration is zero"),
		Session.Preview(Profile, Draft, true).Fixture.Outcome == EUtilityFixtureOutcome::InvalidFixture);

	Profile.Options.RemoveAt(2);
	Profile.Options.RemoveAt(0);
	if (!TestFalse(TEXT("Recook removes the active and cooling options"), static_cast<bool>(Profile.RecookAuthoring()))
		|| !TestTrue(TEXT("Record the first decision on the new revision"), World.ArmCaptureOnRevision(*Agent)))
	{
		return false;
	}
	Agent->WakeUtility();
	if (!TestTrue(TEXT("Capture completes through endpoint I/O"), World.AwaitCapture(*Agent)))
	{
		return false;
	}
	if (!TestTrue(TEXT("The newly admitted frame can be frozen"), Session.Freeze(*Agent)))
	{
		return false;
	}
	const FUtilityDecisionCapture& Capture = Session.GetFrozen();
	TestTrue(TEXT("Frozen frame keeps the original incumbent and cooldown verbatim"),
		Capture.Current.Option == FFixture::Rest && Capture.CooldownCount == 1 && Capture.Cooldowns[0].Option == FFixture::Heal);

	if (!TestTrue(TEXT("Editable projection removes only retired commitment"),
		Session.CopyFrozenInputs(Draft) && Draft.Current.OptionId == 0 && Draft.Current.SubjectId == 0
		&& Draft.CurrentTargetGeneration == 0 && Draft.EnteredTick == 0 && Draft.Cooldowns.IsEmpty()))
	{
		return false;
	}

	const FUtilityEditorPreview Replay = Session.Replay();
	const FUtilityEditorPreview Preview = Session.Preview(Profile, Draft);
	TestTrue(TEXT("Exact replay and editable preview both select Idle"),
		Replay.Fixture.Outcome == EUtilityFixtureOutcome::Passed && Replay.Fixture.Decision.Evaluation.Selection
		&& Preview.Fixture.Outcome == EUtilityFixtureOutcome::Passed && Preview.Fixture.Decision.Evaluation.Selection
		&& Replay.Fixture.Decision.Evaluation.Selection->Key == Preview.Fixture.Decision.Evaluation.Selection->Key
		&& Preview.Fixture.Decision.Evaluation.Selection->Key.OptionId == FFixture::Idle);

	Draft.ExpectedWinner.OptionId = FFixture::Idle;
	Draft.Current.OptionId = FFixture::Rest;
	TestTrue(TEXT("CI fixtures still reject an explicit retired incumbent"),
		Session.Preview(Profile, Draft, true).Fixture.Outcome == EUtilityFixtureOutcome::InvalidFixture);
	Draft.Current = {};
	Draft.Cooldowns.Add({FFixture::Heal, 10});
	TestTrue(TEXT("CI fixtures still reject an explicit retired cooldown"),
		Session.Preview(Profile, Draft, true).Fixture.Outcome == EUtilityFixtureOutcome::InvalidFixture);
	return true;
}
}
#endif
