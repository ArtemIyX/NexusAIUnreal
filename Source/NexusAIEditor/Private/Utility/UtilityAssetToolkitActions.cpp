#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "UtilityEditorText.h"
#include "Utility/NexusUtilityProfile.h"
#include "IDetailsView.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

namespace Nexus::Utility
{
FText FUtilityAssetToolkit::GetStatus() const
{
	return Status;
}

void FUtilityAssetToolkit::HandleAuthoringChanged(const FPropertyChangedEvent&)
{
	InvalidateAuthoring();
}

void FUtilityAssetToolkit::InvalidateAuthoring()
{
	Proposal = {};
	Cooked.reset();
	RebuildNavigation();
	RebuildFixtures();
	RefreshCurve();
	ShowResults(FString{});
	Status = NSLOCTEXT("NexusUtility", "AuthoringChanged", "Authoring changed. Validate Cook or rerun the preview.");
}

bool FUtilityAssetToolkit::HasFixture() const
{
	return HasFitSet() && GetFixture();
}

bool FUtilityAssetToolkit::HasFitSet() const
{
	const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
	return Profile.IsValid() && Set && Set->Profile.Get() == Profile.Get();
}

bool FUtilityAssetToolkit::CanApply() const
{
	return HasFitSet() && Proposal.Status == EUtilityFitStatus::VerifiedProposal;
}

void FUtilityAssetToolkit::ShowResults(const FString& Text)
{
	ResultText = Text;
	if (Results)
	{
		Results->SetText(FText::FromString(Text));
	}
}

void FUtilityAssetToolkit::ShowPreview(FUtilityEditorPreview Preview)
{
	ShowResults(FUtilityEditorText::Preview(Preview));
	Cooked = MoveTemp(Preview.Profile);
	RefreshCurve();
}

FReply FUtilityAssetToolkit::ValidateCook()
{
	if (UNexusUtilityProfile* Asset = Profile.Get())
	{
		FUtilityRuntimeProfileLease Compiled;
		const FUtilityProfileError Error = Asset->CookAuthoring(Compiled);
		const FUtilityRuntimeProfileLease Active = Asset->AcquireRevision();
		const uint64 ActiveRevision = Active ? Active->GetCooked().GetRevision() : 0;
		Cooked = Error ? Active : Compiled;
		RefreshCurve();
		if (Error)
		{
			Status = FText::FromString(FString::Printf(TEXT("Cook rejected · validation code %u · ID %u · active revision %llu"),
				static_cast<unsigned>(Error.Status), Error.Id, ActiveRevision));
		}
		else
		{
			Status = FText::FromString(FString::Printf(TEXT("Cook validated · authored revision %llu · active revision %llu"),
				Compiled->GetCooked().GetRevision(), ActiveRevision));
		}
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::PreviewDraft()
{
	if (const UNexusUtilityProfile* Asset = Profile.Get())
	{
		ShowPreview(Session.Preview(*Asset, Draft->Input));
		Status = NSLOCTEXT("NexusUtility", "DraftPreviewed", "Preview uses the current authoring and editable inputs.");
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::PreviewFixture()
{
	if (HasFixture())
	{
		ShowPreview(Session.Preview(*Profile.Get(), *GetFixture(), true));
		Status = NSLOCTEXT("NexusUtility", "FixturePreviewed", "Fixture evaluated against current authoring.");
	}
	return FReply::Handled();
}

FReply FUtilityAssetToolkit::LoadFixtureInput()
{
	if (!HasFixture())
	{
		return FReply::Handled();
	}
	const FNexusUtilityDecisionFixture& Fixture = *GetFixture();
	FUtilityEditorPreview Checked = Session.Preview(*Profile.Get(), Fixture, true);
	if (FUtilityFixtureRunner::IsInvalid(Checked.Fixture.Outcome))
	{
		ShowPreview(MoveTemp(Checked));
		Status = NSLOCTEXT("NexusUtility", "FixtureCopyRejected", "The fixture must have valid inputs before copying.");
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
	return PreviewDraft();
}

FReply FUtilityAssetToolkit::RunFixtures()
{
	if (HasFitSet())
	{
		FUtilityFixtureRunner Runner;
		ShowResults(FUtilityEditorText::Fixtures(Runner.RunSet(*FixtureSet.Get())));
		Status = NSLOCTEXT("NexusUtility", "FixtureSetEvaluated", "Fixture set evaluated against current authoring.");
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
		Status = NSLOCTEXT("NexusUtility", "FitComplete", "Review the fit and weight changes before applying a proposal.");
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
			if (AuthoringDetails)
			{
				AuthoringDetails->ForceRefresh();
			}
			static_cast<void>(ValidateCook());
		}
		Status = FText::FromString(FUtilityEditorText::Describe(Applied));
	}
	return FReply::Handled();
}
}
