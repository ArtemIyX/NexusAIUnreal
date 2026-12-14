#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityEditorFlowAssets.h"
#include "UtilityFixtureVerification.h"
#include "UtilityWorldFixture.h"
#include "Utility/UtilityEditorSession.h"
#include "Utility/UtilityAgentChoice.h"
#include "Utility/UtilityWeightFitter.h"
#include "Editor.h"
#include "Misc/App.h"

namespace Nexus::Utility::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUtilityEditorFlowTest, "NexusAI.Utility.Editor.FullFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUtilityEditorFlowTest::RunTest(const FString&)
{
	using FFixture = FUtilityFixtureVerification;
	FUtilityEditorFlowAssets Assets;
	if (!TestTrue(TEXT("Authoring is saved through Unreal SavePackage"), Assets.Create()))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Original = Assets.GetProfile()->AcquireRevision();
	if (!TestTrue(TEXT("Save cooks canonical data"), static_cast<bool>(Original))
		|| !TestTrue(TEXT("Profile is unloaded before the actual package reload"), Assets.ReloadProfile())
		|| !TestTrue(FApp::CanEverRender() ? TEXT("Content Browser routing opens the real Utility asset toolkit")
			: TEXT("NullRHI declines to open a native window"), Assets.OpenToolkit()))
	{
		return false;
	}
	UNexusUtilityProfile& Profile = *Assets.GetProfile();
	UNexusUtilityFixtureSet& Set = *Assets.GetSet();
	const uint64 OriginalRevision = Original->GetCooked().GetRevision();
	const FUtilityRuntimeProfileLease Reloaded = Profile.AcquireRevision();
	if (!TestTrue(TEXT("Package reload republishes identical canonical cooked bytes"),
		Reloaded && Reloaded->GetCooked().GetRevision() == OriginalRevision))
	{
		return false;
	}

	FUtilityEditorSession Session;
	const FUtilityEditorPreview Before = Session.Preview(Profile, Set.Fixtures[0], true);
	if (!TestTrue(TEXT("Authored profile preview initially selects Rest and fails the Heal fixture"),
		Before.Profile && Before.Fixture.Outcome == EUtilityFixtureOutcome::WinnerMismatch && Before.Fixture.Decision.Evaluation.Selection
		&& Before.Fixture.Decision.Evaluation.Selection->Key.OptionId == FFixture::Rest))
	{
		return false;
	}
	const FUtilityProfileOption* Heal = Before.Profile->GetCooked().FindOption(FFixture::Heal);
	TestTrue(TEXT("Curve preview uses the exact 64-point cooked LUT"),
		Heal && Heal->ConsiderationCount == 1 && Heal->Considerations[0].Samples.size() == FUtilityProfileLimits::CurveSamples
		&& Heal->Considerations[0].Samples.front() == 0.0F && Heal->Considerations[0].Samples.back() == 1.0F);

	FUtilityWorldFixture Live;
	if (!TestTrue(TEXT("Game world starts"), Live.Start()))
	{
		return false;
	}
	UNexusUtilityAgentComponent* Agent = Live.Spawn(Profile, true);
	if (!TestNotNull(TEXT("Live own-body agent is registered"), Agent))
	{
		return false;
	}
	const FUtilityFactSample Health[]{ {FFixture::Health, EUtilityFactType::Float32, EUtilityFactSource::OwnBody, 0.75} };
	if (!TestFalse(TEXT("Owning body publishes Health=.75"), static_cast<bool>(Agent->SetOwnBodyFacts(Health, true)))
		|| !TestTrue(TEXT("One-shot recording queues"), Agent->RequestUtilityCapture()))
	{
		return false;
	}
	TestFalse(TEXT("Capture cannot be read before the scheduler admits a decision"), Session.Freeze(*Agent));
	if (!TestTrue(TEXT("Capture arrives through the external client"), Live.AwaitCapture(*Agent)))
	{
		return false;
	}
	AIRuntime::FUtilityCaptureArtifact Artifact;
	const FNexusUtilityClientHandle Client = Agent->GetUtilityClientHandle();
	if (!TestTrue(TEXT("Capture includes the exact cached post-decision envelope"),
		Client.Session && Client.Session->CopyCapture(Client.Token, Artifact).Status == EUtilityClientStatus::Ready))
	{
		return false;
	}
	const FUtilityAgentObservation Previous = Artifact.PostDecision.Observation;
	if (!TestTrue(TEXT("Owning body starts in Rest and frozen replay selects the exact recorded choice"),
		Previous.Choice.Identity.Option == FFixture::Rest && Session.Freeze(*Agent)))
	{
		return false;
	}
	const FUtilityEditorPreview Replayed = Session.Replay();
	TestTrue(TEXT("Recorded replay uses original revision and actual seed and choice"),
		Replayed.Profile && Replayed.Profile->GetCooked().GetRevision() == OriginalRevision
		&& Replayed.Fixture.Decision.Evaluation.Selection && Session.GetFrozen().Result.Evaluation.Selection
		&& Replayed.Fixture.Decision.Evaluation.Selection->Key == Session.GetFrozen().Result.Evaluation.Selection->Key
		&& Session.GetFrozen().Tick == Previous.LastEvaluation);
	FNexusUtilityDecisionFixture Tweak;
	if (TestTrue(TEXT("An owned capture can be copied into editable typed inputs"), Session.CopyFrozenInputs(Tweak))
		&& TestEqual(TEXT("Only the supplied Health fact is copied"), Tweak.Facts.Num(), 1))
	{
		Tweak.Facts[0].Value = 0.9;
		const FUtilityEditorPreview Tweaked = Session.Preview(Profile, Tweak);
		TestTrue(TEXT("Tweak is a separate preview"), Tweaked.Fixture.Outcome == EUtilityFixtureOutcome::Passed
			&& Session.GetFrozen().Agent.Read(0) == 0.75);
	}

	const UNexusUtilityFixtureSet* Sets[]{&Set};
	const FUtilityFitResult Proposal = FUtilityWeightFitter::Fit(Profile, Sets);
	const FUtilityRuntimeProfileLease BeforeApply = Profile.AcquireRevision();
	if (!TestTrue(TEXT("The verified fit leaves authored and live state untouched before Apply"),
		Proposal.Status == EUtilityFitStatus::VerifiedProposal && Profile.Options[2].Weight == 1.0F
		&& BeforeApply && BeforeApply->GetCooked().GetRevision() == OriginalRevision
		&& Agent->GetUtilityObservation().Choice == Previous.Choice)
		|| !TestTrue(TEXT("Apply explicitly publishes the verified result"),
			FUtilityWeightFitter::Apply(Profile, Sets, Proposal) == EUtilityFitApplyStatus::Applied))
	{
		return false;
	}
	const FUtilityRuntimeProfileLease Applied = Profile.AcquireRevision();
	if (!TestTrue(TEXT("Apply publishes an active fitted revision"), static_cast<bool>(Applied)))
	{
		return false;
	}
	const uint64 FittedRevision = Applied->GetCooked().GetRevision();
	const FUtilityEditorPreview After = Session.Preview(Profile, Set.Fixtures[0], true);
	TestTrue(TEXT("Fitted authoring passes the fixture with its live relative margin"),
		After.Fixture.Outcome == EUtilityFixtureOutcome::Passed && After.Fixture.Decision.Evaluation.Selection
		&& After.Fixture.Decision.Evaluation.Selection->Key.OptionId == FFixture::Heal && FittedRevision != OriginalRevision);
	const bool bUndid = GEditor && GEditor->UndoTransaction();
	const FUtilityRuntimeProfileLease Undone = Profile.AcquireRevision();
	if (!TestTrue(TEXT("Undo restores original authored weight and cooked revision"),
			bUndid && Profile.Options[2].Weight == 1.0F && Undone && Undone->GetCooked().GetRevision() == OriginalRevision))
	{
		return false;
	}
	const bool bRedid = GEditor && GEditor->RedoTransaction();
	const FUtilityRuntimeProfileLease Redone = Profile.AcquireRevision();
	if (!TestTrue(TEXT("Redo republishes the fitted revision"), bRedid && Redone && Redone->GetCooked().GetRevision() == FittedRevision))
	{
		return false;
	}
	TestTrue(TEXT("The running agent still holds the old revision before admission"), Agent->GetUtilityObservation().Choice == Previous.Choice);

	Agent->WakeUtility();
	if (!TestTrue(TEXT("Fitted revision is admitted asynchronously"),
		Live.AwaitEvaluation(*Agent, Previous.EvaluationCount, FittedRevision, FFixture::Heal)))
	{
		return false;
	}
	const FUtilityAgentObservation Next = Agent->GetUtilityObservation();
	TestTrue(TEXT("Next admitted evaluation adopts fitted revision with a real HFSM Exit and Enter"),
		Next.EvaluationCount > Previous.EvaluationCount && Next.bLastEvaluationWoke && Next.Choice.Revision == FittedRevision
		&& Next.LastExit.Identity.Option == FFixture::Rest && Next.LastExit.Revision == OriginalRevision
		&& Next.LastEnter.Identity.Option == FFixture::Heal && Next.LastEnter.Revision == FittedRevision);
	TestTrue(TEXT("Fitted profile is resaved as an Unreal package"), Assets.SaveProfile());

	const float FittedWeight = Profile.Options[2].Weight;
	Profile.Options[2].Weight = 2.0F;
	const FUtilityEditorPreview Invalid = Session.Preview(Profile, Set.Fixtures[0], true);
	const bool bRejected = static_cast<bool>(Profile.RecookAuthoring());
	Profile.Options[2].Weight = FittedWeight;
	const FUtilityRuntimeProfileLease Retained = Profile.AcquireRevision();
	TestTrue(TEXT("Invalid authoring preserves the last good cooked revision"), Invalid.Fixture.Error && bRejected
		&& Retained && Retained->GetCooked().GetRevision() == FittedRevision);
	const FUtilityEditorPreview FrozenAfter = Session.Replay();
	TestTrue(TEXT("Frozen replay retains its old lease after authoring and live revision advance"),
		FrozenAfter.Profile && FrozenAfter.Profile->GetCooked().GetRevision() == OriginalRevision);
	UE_LOG(LogTemp, Display,
		TEXT("NEXUS_UTILITY_EDITOR_FLOW profile=710 fixture=711/1 old=%llu new=%llu tick=%llu seed=%llu exit=%u enter=%u"),
		OriginalRevision, FittedRevision, Next.LastEvaluation, Session.GetFrozen().Seed,
		Next.LastExit.Identity.Option, Next.LastEnter.Identity.Option);
	return true;
}
}
#endif
