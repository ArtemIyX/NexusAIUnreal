#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "SUtilityPreviewFacts.h"
#include "UtilityEditorText.h"
#include "Utility/NexusUtilityProfile.h"
#include "HAL/PlatformTime.h"
#include "IDetailsView.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"

namespace Nexus::Utility
{
namespace
{
FText AuthoringPendingStatus()
{
	return NSLOCTEXT("NexusUtility", "AuthoringChanged", "Profile edited. Curve validation pending.");
}
}
FText FUtilityAssetToolkit::GetStatus() const
{
	return Status;
}

void FUtilityAssetToolkit::HandleAuthoringChanged(const FPropertyChangedEvent& Event)
{
	if (bCreatingReference)
	{
		return;
	}

	const TOptional<FUtilityEditorAuthoringRefresh> Refresh = FUtilityEditorPresentation::ClassifyAuthoringChange(Event);
	if (!Refresh.IsSet())
	{
		return;
	}

	if (Refresh->bRefreshFactInputControls)
	{
		RefreshPreviewInputs();
	}
	InvalidateAuthoring(Refresh->ChangedKind);
	if (Refresh->bRebuildForm)
	{
		RequestAuthoringForm();
	}
}

void FUtilityAssetToolkit::HandleFixtureChanged(const FPropertyChangedEvent&)
{
	Proposal = {};
	RebuildFixtures();
	InvalidatePreview();
}

void FUtilityAssetToolkit::HandleDraftChanged(const FPropertyChangedEvent&)
{
	RefreshPreviewInputs();
	InvalidatePreview();
}

void FUtilityAssetToolkit::HandleManualInputChanged()
{
	if (DraftDetails)
	{
		DraftDetails->ForceRefresh();
	}
	InvalidatePreview();
}

void FUtilityAssetToolkit::RefreshPreviewInputs()
{
	if (PreviewFacts)
	{
		PreviewFacts->Refresh();
	}
}

void FUtilityAssetToolkit::InvalidatePreview(bool bRefreshCurve)
{
	bPreviewStale = PreviewOutput.IsSet() || !ResultText.IsEmpty();
	PreviewIssue = FText::GetEmpty();
	bCurveUsesFrozenCapture = false;
	CurveInputs.Reset();
	CurveTarget = {};
	CurveTargetOption = 0;
	if (bRefreshCurve)
	{
		RefreshCurve();
	}
}

void FUtilityAssetToolkit::InvalidateAuthoring(EUtilityEditorItemKind ChangedKind)
{
	Proposal = {};
	SetValidationDiagnostic({});
	FallbackCreationNotice = FText::GetEmpty();
	bCookedCurveStale = true;
	InvalidatePreview(false);
	if (ChangedKind != EUtilityEditorItemKind::Profile)
	{
		RebuildNavigation(ChangedKind);
	}
	if (ChangedKind == EUtilityEditorItemKind::None || ChangedKind == EUtilityEditorItemKind::Fact)
	{
		RefreshPreviewInputs();
	}
	QueueAuthoringCook();
	SetStatus(AuthoringPendingStatus(), EStatusTone::Warning);
}

void FUtilityAssetToolkit::QueueAuthoringCook()
{
	constexpr float AuthoringCookDelaySeconds = 0.18F;
	AuthoringCookDue = FPlatformTime::Seconds() + AuthoringCookDelaySeconds;
	bAuthoringCookPending = true;
	if (AuthoringBody && !AuthoringCookTimer.IsValid())
	{
		AuthoringCookTimer = AuthoringBody->RegisterActiveTimer(AuthoringCookDelaySeconds,
			FWidgetActiveTimerDelegate::CreateSP(this, &FUtilityAssetToolkit::CookAuthoringAfterEdit));
	}
}

void FUtilityAssetToolkit::CancelAuthoringCook()
{
	bAuthoringCookPending = false;
	if (const TSharedPtr<FActiveTimerHandle> Timer = AuthoringCookTimer.Pin(); Timer && AuthoringBody)
	{
		AuthoringBody->UnRegisterActiveTimer(Timer.ToSharedRef());
	}
	AuthoringCookTimer.Reset();
}

EActiveTimerReturnType FUtilityAssetToolkit::CookAuthoringAfterEdit(double, float)
{
	if (bAuthoringCookPending && FPlatformTime::Seconds() < AuthoringCookDue)
	{
		return EActiveTimerReturnType::Continue;
	}
	const bool bShouldCook = bAuthoringCookPending;
	bAuthoringCookPending = false;
	AuthoringCookTimer.Reset();
	if (const UNexusUtilityProfile* Asset = Profile.Get(); bShouldCook && Asset)
	{
		const FUtilityProfileError Error = CompileAuthoringCurve(*Asset);
		if (!Status.EqualTo(AuthoringPendingStatus()))
		{
			return EActiveTimerReturnType::Stop;
		}
		if (Error)
		{
			SetStatus(NSLOCTEXT("NexusUtility", "AuthoringCookFailed", "Fix the highlighted profile issue."), EStatusTone::Error);
		}
		else if (bPreviewStale)
		{
			SetStatus(NSLOCTEXT("NexusUtility", "AuthoringValidatedPreviewStale", "Profile validated. Run Preview to update the result."), EStatusTone::Warning);
		}
		else
		{
			SetStatus(NSLOCTEXT("NexusUtility", "AuthoringValidated", "Profile validated."), EStatusTone::Success);
		}
	}
	return EActiveTimerReturnType::Stop;
}

FUtilityProfileError FUtilityAssetToolkit::CompileAuthoringCurve(const UNexusUtilityProfile& Asset)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_CookAuthoringCurve);
	FUtilityRuntimeProfileLease Compiled;
	const FUtilityProfileError Error = Asset.CookAuthoring(Compiled);
	bCookedCurveStale = static_cast<bool>(Error);
	if (!Error)
	{
		Cooked = MoveTemp(Compiled);
	}
	SetValidationDiagnostic(Error);
	RefreshCurve();
	return Error;
}

bool FUtilityAssetToolkit::HasFixture() const
{
	const FNexusUtilityDecisionFixture* Fixture = GetFixture();
	return HasFitSet() && Fixture && Fixture->Id > 0;
}

bool FUtilityAssetToolkit::HasFitSet() const
{
	const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
	return Profile.IsValid() && Set && Set->Profile.Get() == Profile.Get() && Set->SetId > 0 && !Set->Fixtures.IsEmpty();
}

bool FUtilityAssetToolkit::CanApply() const
{
	return HasFitSet() && Proposal.Status == EUtilityFitStatus::VerifiedProposal;
}

void FUtilityAssetToolkit::ShowResults(const FString& Text, TOptional<FUtilityEditorPreviewView> Output)
{
	ResultText = Text;
	PreviewOutput = MoveTemp(Output);
	PreviewIssue = FText::GetEmpty();
	bPreviewStale = false;
	const FText Document = FText::FromString(Text);
	if (Results)
	{
		Results->SetText(Document);
	}
	if (DecisionDetails)
	{
		DecisionDetails->SetText(Document);
	}
	RefreshPreviewResults();
}

void FUtilityAssetToolkit::SetValidationDiagnostic(FUtilityProfileError Error)
{
	ValidationDiagnostic = {};
	if (const UNexusUtilityProfile* Asset = Profile.Get(); Asset && Error)
	{
		ValidationDiagnostic = FUtilityEditorPresentation::DescribeValidation(*Asset, Error);
	}
	ValidationAction = FText::GetEmpty();
	if (ValidationDiagnostic.Message.IsEmpty())
	{
		ValidationTitle = FText::GetEmpty();
		return;
	}
	ValidationTitle = NSLOCTEXT("NexusUtility", "ValidationIssue", "Profile validation issue");
	if (const FNavigationItem* Target = NavigationItems.FindByPredicate([this](const FNavigationItem& Item)
	{
		return ValidationDiagnostic.MatchesItem(Item->Kind, Item->Index);
	}))
	{
		const FText Field = ValidationDiagnostic.GetFieldLabel();
		FText TargetName = (*Target)->Label;
		if (ValidationDiagnostic.RuleIndex != INDEX_NONE)
		{
			TargetName = FText::Format(ValidationDiagnostic.Property == TEXT("Considerations")
				? NSLOCTEXT("NexusUtility", "ConsiderationTarget", "{0} · Consideration {1}")
				: NSLOCTEXT("NexusUtility", "ConditionTarget", "{0} · Condition {1}"),
				TargetName, FText::AsNumber(ValidationDiagnostic.RuleIndex + 1));
		}
		ValidationTitle = Field.IsEmpty() ? TargetName : FText::Format(
			NSLOCTEXT("NexusUtility", "ValidationFieldTitle", "{0} · {1}"), TargetName, Field);
		ValidationAction = Field.IsEmpty() ? NSLOCTEXT("NexusUtility", "GoToItem", "Go to item") : FText::Format(
			NSLOCTEXT("NexusUtility", "GoToProperty", "Go to {0}"), Field);
	}
}

void FUtilityAssetToolkit::ShowPreview(FUtilityEditorPreview Preview, const FNexusUtilityDecisionFixture* Inputs)
{
	const UNexusUtilityProfile* Asset = Profile.Get();
	if (!Asset)
	{
		return;
	}
	FUtilityEditorPreviewView View = FUtilityEditorPresentation::BuildPreview(*Asset, Preview);
	if (Inputs)
	{
		CancelAuthoringCook();
		bCookedCurveStale = !Preview.Profile;
		if (Preview.Profile)
		{
			Cooked = Preview.Profile;
		}
		SetValidationDiagnostic(Preview.Profile ? FUtilityProfileError{} : Preview.Fixture.Error);
	}
	if (!Preview.Profile || FUtilityFixtureRunner::IsInvalid(Preview.Fixture.Outcome))
	{
		InvalidatePreview();
		if (ValidationDiagnostic.Message.IsEmpty())
		{
			PreviewIssue = View.Diagnostic.Message.IsEmpty() ? View.Status : View.Diagnostic.Message;
		}
		return;
	}

	ShowResults(FUtilityEditorText::Preview(Preview), TOptional<FUtilityEditorPreviewView>{MoveTemp(View)});
	if (Inputs)
	{
		CurveInputs.Emplace(*Inputs);
	}
	else
	{
		CurveInputs.Reset();
	}
	bCurveUsesFrozenCapture = Inputs == nullptr;
	CurveTarget = Preview.Fixture.Decision.Target;
	const auto& Selection = Preview.Fixture.Decision.Evaluation.Selection;
	CurveTargetOption = Selection ? Selection->Key.OptionId : 0;
	RefreshCurve();
}

FReply FUtilityAssetToolkit::ValidateCook()
{
	CancelAuthoringCook();
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		if (CompileAuthoringCurve(*Asset))
		{
			SetStatus(NSLOCTEXT("NexusUtility", "ValidationFailed", "Fix the highlighted profile issue before previewing."), EStatusTone::Error);
		}
		else
		{
			SetStatus(NSLOCTEXT("NexusUtility", "ValidationPassed", "Validation found no issues."), EStatusTone::Success);
		}
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::RunPreview()
{
	if (!bUseFixtureInput)
	{
		return PreviewDraft();
	}
	if (!HasFixture())
	{
		InvalidatePreview();
		PreviewIssue = NSLOCTEXT("NexusUtility", "UnavailableFixture", "The selected fixture is unavailable. Check the Fixture Set or switch to manual inputs.");
		SetStatus(NSLOCTEXT("NexusUtility", "UnavailableFixtureStatus", "Choose a valid fixture or use manual inputs."), EStatusTone::Warning);
		return FReply::Handled();
	}
	return PreviewFixture();
}

FReply FUtilityAssetToolkit::PreviewDraft()
{
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_PreviewDraft);
		FUtilityEditorPreview Preview = Session.Preview(*Asset, Draft->Input);
		const bool bValid = Preview.Profile && !FUtilityFixtureRunner::IsInvalid(Preview.Fixture.Outcome);
		ShowPreview(MoveTemp(Preview), &Draft->Input);
		SetStatus(bValid ? NSLOCTEXT("NexusUtility", "DraftPreviewed", "Preview uses the current authoring and editable inputs.")
			: NSLOCTEXT("NexusUtility", "DraftPreviewBlocked", "Fix the profile or its preview inputs."), bValid ? EStatusTone::Success : EStatusTone::Error);
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::PreviewFixture()
{
	if (HasFixture())
	{
		const FNexusUtilityDecisionFixture& Fixture = *GetFixture();
		TRACE_CPUPROFILER_EVENT_SCOPE(NexusUtilityEditor_PreviewFixture);
		FUtilityEditorPreview Preview = Session.Preview(*Profile.Get(), Fixture, true);
		const bool bValid = Preview.Profile && !FUtilityFixtureRunner::IsInvalid(Preview.Fixture.Outcome);
		const bool bPassed = bValid && Preview.Fixture.Outcome == EUtilityFixtureOutcome::Passed;
		ShowPreview(MoveTemp(Preview), &Fixture);
		SetStatus(bValid ? NSLOCTEXT("NexusUtility", "FixturePreviewed", "Fixture evaluated against current authoring.")
			: NSLOCTEXT("NexusUtility", "FixturePreviewBlocked", "Fix the profile or the selected fixture."),
			bPassed ? EStatusTone::Success : bValid ? EStatusTone::Warning : EStatusTone::Error);
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::LoadFixtureInput()
{
	if (!HasFixture())
	{
		SetStatus(NSLOCTEXT("NexusUtility", "FixtureCopyUnavailable", "Choose a valid fixture to copy its inputs."), EStatusTone::Warning);
		return FReply::Handled();
	}
	const FNexusUtilityDecisionFixture& Fixture = *GetFixture();
	FUtilityEditorPreview Checked = Session.Preview(*Profile.Get(), Fixture, true);
	if (!Checked.Profile || FUtilityFixtureRunner::IsInvalid(Checked.Fixture.Outcome))
	{
		ShowPreview(MoveTemp(Checked), &Fixture);
		SetStatus(NSLOCTEXT("NexusUtility", "FixtureCopyRejected", "The fixture must have valid inputs before copying."), EStatusTone::Error);
		return FReply::Handled();
	}
	Draft->Input = Fixture;
	Draft->Input.ExpectedWinner = {};
	Draft->Input.ExpectedOrder.Reset();
	Draft->Input.MinimumRelativeMargin = 0.0;
	if (DraftDetails)
	{
		DraftDetails->ForceRefresh();
	}
	RefreshPreviewInputs();
	bUseFixtureInput = false;
	RebuildFixtures();

	FUtilityFixtureRunner Runner;
	Checked.Fixture = Runner.Preview(*Checked.Profile, Draft->Input);
	const bool bValid = !FUtilityFixtureRunner::IsInvalid(Checked.Fixture.Outcome);
	ShowPreview(MoveTemp(Checked), &Draft->Input);
	SetStatus(bValid ? NSLOCTEXT("NexusUtility", "FixtureCopied", "Fixture inputs copied into the editable preview.")
		: NSLOCTEXT("NexusUtility", "FixtureCopiedPreviewBlocked", "Fixture inputs copied. Check the preview issue."),
		bValid ? EStatusTone::Success : EStatusTone::Error);
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::RunFixtures()
{
	if (HasFitSet())
	{
		FUtilityFixtureRunner Runner;
		ShowResults(FUtilityEditorText::Fixtures(Runner.RunSet(*FixtureSet.Get())));
		SetStatus(NSLOCTEXT("NexusUtility", "FixtureSetEvaluated", "Fixture set evaluated against current authoring."));
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::FitWeights()
{
	if (HasFitSet())
	{
		const UNexusUtilityFixtureSet* Sets[]{FixtureSet.Get()};
		Proposal = FUtilityWeightFitter::Fit(*Profile.Get(), Sets);
		ShowResults(FUtilityEditorText::Fit(Proposal));
		SetStatus(NSLOCTEXT("NexusUtility", "FitComplete", "Review the fit and weight changes before applying a proposal."));
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::ApplyFit()
{
	if (CanApply())
	{
		const UNexusUtilityFixtureSet* Sets[]{FixtureSet.Get()};
		const EUtilityFitApplyStatus Applied = FUtilityWeightFitter::Apply(*Profile.Get(), Sets, Proposal);
		Proposal = {};
		if (Applied == EUtilityFitApplyStatus::Applied)
		{
			InvalidateAuthoring(EUtilityEditorItemKind::Profile);
			RequestAuthoringForm();
			static_cast<void>(ValidateCook());
		}
		SetStatus(FText::FromString(FUtilityEditorText::Describe(Applied)),
			Applied == EUtilityFitApplyStatus::Applied ? EStatusTone::Success : EStatusTone::Warning);
	}
	return FReply::Handled();
}
}
