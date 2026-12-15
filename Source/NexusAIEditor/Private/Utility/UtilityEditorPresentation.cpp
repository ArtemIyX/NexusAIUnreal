#include "Utility/UtilityEditorPresentation.h"
#include "Containers/BitArray.h"
#include "Containers/Map.h"
#include "UObject/UnrealType.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/UtilityEditorPreview.h"
#include "Utility/UtilityFixtureRunner.h"

namespace Nexus::Utility
{
namespace
{
FText DescribeOutcome(EUtilityFixtureOutcome Outcome)
{
	switch (Outcome)
	{
	case EUtilityFixtureOutcome::Passed: return NSLOCTEXT("NexusUtilityPreview", "Ready", "Preview ready");
	case EUtilityFixtureOutcome::InvalidSet: return NSLOCTEXT("NexusUtilityPreview", "InvalidSet", "Choose a valid fixture set.");
	case EUtilityFixtureOutcome::InvalidFixture: return NSLOCTEXT("NexusUtilityPreview", "InvalidFixture", "Review the preview inputs.");
	case EUtilityFixtureOutcome::InvalidProfile: return NSLOCTEXT("NexusUtilityPreview", "InvalidProfile", "The profile could not be evaluated.");
	case EUtilityFixtureOutcome::InvalidFact: return NSLOCTEXT("NexusUtilityPreview", "InvalidFact", "Check the input fact and its value against the profile.");
	case EUtilityFixtureOutcome::InvalidTarget: return NSLOCTEXT("NexusUtilityPreview", "InvalidTarget", "Check the target inputs against the profile.");
	case EUtilityFixtureOutcome::InvalidExpectation: return NSLOCTEXT("NexusUtilityPreview", "InvalidExpectation", "Review the expected choices in the fixture.");
	case EUtilityFixtureOutcome::ExpectationUnavailable: return NSLOCTEXT("NexusUtilityPreview", "Unavailable", "An expected choice was unavailable.");
	case EUtilityFixtureOutcome::WinnerMismatch: return NSLOCTEXT("NexusUtilityPreview", "WinnerChanged", "The selected option differs from the fixture's expectation.");
	case EUtilityFixtureOutcome::OrderMismatch: return NSLOCTEXT("NexusUtilityPreview", "OrderChanged", "The order differs from the fixture's expectation.");
	case EUtilityFixtureOutcome::Tie: return NSLOCTEXT("NexusUtilityPreview", "Tie", "Expected choices tied.");
	case EUtilityFixtureOutcome::Margin: return NSLOCTEXT("NexusUtilityPreview", "Margin", "The score margin is smaller than the fixture requires.");
	}
	return NSLOCTEXT("NexusUtilityPreview", "UnknownOutcome", "The preview returned an unknown result.");
}

FText DescribeRow(const FUtilityFixtureRow& Row)
{
	switch (Row.Input.Rejection)
	{
	case EUtilityRejection::TargetUnavailable: return NSLOCTEXT("NexusUtilityPreview", "TargetUnavailable", "Target input is unavailable");
	case EUtilityRejection::NoTarget: return NSLOCTEXT("NexusUtilityPreview", "NoTarget", "No target in the input");
	case EUtilityRejection::StaleTarget: return NSLOCTEXT("NexusUtilityPreview", "StaleTarget", "Target input expired");
	case EUtilityRejection::IncompatibleTargetFacts: return NSLOCTEXT("NexusUtilityPreview", "TargetFacts", "Target facts do not match the profile");
	case EUtilityRejection::GateRejected: return NSLOCTEXT("NexusUtilityPreview", "GateRejected", "Entry conditions were not met");
	case EUtilityRejection::MissingFact: return NSLOCTEXT("NexusUtilityPreview", "MissingFact", "A required fact is missing");
	case EUtilityRejection::MissingPersonality: return NSLOCTEXT("NexusUtilityPreview", "MissingPersonality", "A personality fact is missing");
	case EUtilityRejection::Cooldown: return NSLOCTEXT("NexusUtilityPreview", "Cooldown", "On cooldown");
	case EUtilityRejection::None: break;
	}
	switch (Row.Evaluation.Disposition)
	{
	case EUtilityCandidateDisposition::Ineligible: return NSLOCTEXT("NexusUtilityPreview", "Ineligible", "Ineligible");
	case EUtilityCandidateDisposition::OnCooldown: return NSLOCTEXT("NexusUtilityPreview", "Cooldown", "On cooldown");
	case EUtilityCandidateDisposition::NonFiniteInput: return NSLOCTEXT("NexusUtilityPreview", "NonFinite", "A fact value is not finite");
	case EUtilityCandidateDisposition::ZeroPreference: return NSLOCTEXT("NexusUtilityPreview", "ZeroScore", "Zero preference");
	case EUtilityCandidateDisposition::BelowThreshold: return NSLOCTEXT("NexusUtilityPreview", "BelowThreshold", "Below bucket threshold");
	case EUtilityCandidateDisposition::Qualified: return NSLOCTEXT("NexusUtilityPreview", "Qualified", "Qualified");
	}
	return NSLOCTEXT("NexusUtilityPreview", "UnknownDisposition", "Unknown eligibility");
}

FText DescribeSelection(EUtilitySelectionReason Reason)
{
	switch (Reason)
	{
	case EUtilitySelectionReason::BestScore:
		return NSLOCTEXT("NexusUtilityPreview", "BySelectionPolicy", "Selected by the profile's scoring and selection rules.");
	case EUtilitySelectionReason::HigherRank:
		return NSLOCTEXT("NexusUtilityPreview", "HigherRank", "Selected from a higher-priority bucket.");
	case EUtilitySelectionReason::MinimumDuration:
		return NSLOCTEXT("NexusUtilityPreview", "MinimumDuration", "Kept the current option until its minimum duration expires.");
	case EUtilitySelectionReason::SwitchMargin:
		return NSLOCTEXT("NexusUtilityPreview", "SwitchMargin", "Kept the current option because the alternative did not clear the switch margin.");
	}
	return {};
}

struct FOptionDisplay
{
	FText Option;
	FText Bucket;
};

FOptionDisplay GetOptionDisplay(const UNexusUtilityProfile& Asset, const FUtilityCookedProfile* Cooked, uint32 OptionId)
{
	const FNexusUtilityOption* Authored = Asset.Options.FindByPredicate([OptionId](const FNexusUtilityOption& Option)
	{
		return Option.Id > 0 && static_cast<uint32>(Option.Id) == OptionId;
	});
	FOptionDisplay Display;
	Display.Option = Authored && !Authored->Name.IsNone() ? FText::FromName(Authored->Name) : FText::Format(
		NSLOCTEXT("NexusUtilityPreview", "OptionId", "Option {0}"), FText::AsNumber(OptionId));
	const FUtilityProfileOption* Option = Cooked ? Cooked->FindOption(OptionId) : nullptr;
	if (Option)
	{
		const FNexusUtilityBucket* Bucket = Asset.Buckets.FindByPredicate([Option](const FNexusUtilityBucket& Entry)
		{
			return Entry.Id > 0 && static_cast<uint32>(Entry.Id) == Option->BucketId;
		});
		Display.Bucket = Bucket && !Bucket->Name.IsNone() ? FText::FromName(Bucket->Name) : FText::Format(
			NSLOCTEXT("NexusUtilityPreview", "BucketId", "Bucket {0}"), FText::AsNumber(Option->BucketId));
	}
	return Display;
}
}

TOptional<FUtilityEditorAuthoringRefresh> FUtilityEditorPresentation::ClassifyAuthoringChange(const FPropertyChangedEvent& Event)
{
	if ((Event.ChangeType & EPropertyChangeType::Interactive) != 0)
	{
		return {};
	}

	const FName Property = Event.GetPropertyName();
	const FName Member = Event.GetMemberPropertyName();
	constexpr uint32 StructuralChanges = EPropertyChangeType::ArrayAdd | EPropertyChangeType::ArrayRemove
		| EPropertyChangeType::ArrayClear | EPropertyChangeType::Duplicate | EPropertyChangeType::ArrayMove;
	const bool bStructural = (Event.ChangeType & StructuralChanges) != 0;
	const bool bIdentity = Property == TEXT("Name") || Property == TEXT("Id");
	FUtilityEditorAuthoringRefresh Refresh;
	if (Member == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Facts))
	{
		if (bIdentity || bStructural || Property == TEXT("Type"))
		{
			Refresh.ChangedKind = EUtilityEditorItemKind::Fact;
		}
		else if (Property == TEXT("Source") || Property == TEXT("Minimum") || Property == TEXT("Maximum")
			|| Property == TEXT("bHasDefault") || Property == TEXT("DefaultValue"))
		{
			Refresh.bRefreshFactInputControls = true;
		}
	}
	else if (Member == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Buckets))
	{
		if (bIdentity || bStructural || Property == TEXT("Rank"))
		{
			Refresh.ChangedKind = EUtilityEditorItemKind::Bucket;
		}
	}
	else if (Member == GET_MEMBER_NAME_CHECKED(UNexusUtilityProfile, Options))
	{
		if (bIdentity || (bStructural && Property == Member))
		{
			Refresh.ChangedKind = EUtilityEditorItemKind::Option;
		}
	}
	else if (Member.IsNone())
	{
		Refresh.ChangedKind = EUtilityEditorItemKind::None;
	}

	Refresh.bRebuildForm = bStructural || Property.IsNone() || bIdentity || Property == TEXT("CurveShape")
		|| Property == TEXT("EnterGate") || Property == TEXT("Selection") || Property == TEXT("bHasDefault")
		|| Property == TEXT("BucketId") || Property == TEXT("Intent");
	return Refresh;
}

FUtilityEditorPreviewView FUtilityEditorPresentation::BuildPreview(
	const UNexusUtilityProfile& Asset, const FUtilityEditorPreview& Preview)
{
	FUtilityEditorPreviewView View;
	const FUtilityFixtureResult& Result = Preview.Fixture;
	View.Outcome = Result.Outcome;
	View.Status = DescribeOutcome(View.Outcome);
	if (FUtilityFixtureRunner::IsInvalid(Result.Outcome))
	{
		if (!Preview.Profile && Result.Error)
		{
			View.Diagnostic = DescribeValidation(Asset, Result.Error);
		}
		else if (Result.Error && Result.Outcome == EUtilityFixtureOutcome::InvalidFact && Result.Error.Id != 0)
		{
			View.Diagnostic.Message = FText::Format(
				NSLOCTEXT("NexusUtilityPreview", "InvalidFactInputId", "Check the preview value for fact {0}."),
				FText::AsNumber(Result.Error.Id));
		}
		return View;
	}

	const FUtilityCookedProfile* Cooked = Preview.Profile ? &Preview.Profile->GetCooked() : nullptr;
	const std::optional<FUtilitySelection>& Selection = Result.Decision.Evaluation.Selection;
	TMap<uint32, FOptionDisplay> Labels;
	View.Rows.Reserve(Result.Rows.Num());
	TBitArray<> Projected(false, Result.Rows.Num());
	const auto AppendRow = [&](int32 Index)
	{
		if (!Result.Rows.IsValidIndex(Index) || Projected[Index])
		{
			return;
		}
		Projected[Index] = true;
		const FUtilityFixtureRow& Source = Result.Rows[Index];
		const FUtilityCandidateKey& Key = Source.Input.Key;
		FOptionDisplay* Label = Labels.Find(Key.OptionId);
		if (!Label)
		{
			Label = &Labels.Add(Key.OptionId, GetOptionDisplay(Asset, Cooked, Key.OptionId));
		}
		FUtilityEditorPreviewRow& Row = View.Rows.AddDefaulted_GetRef();
		Row.Option = Label->Option;
		Row.Bucket = Label->Bucket;
		Row.Reason = DescribeRow(Source);
		Row.OptionId = Key.OptionId;
		Row.SubjectId = Key.SubjectId;
		Row.bSelected = Selection && Selection->Key == Key;
		Row.bQualified = Source.Evaluation.Disposition == EUtilityCandidateDisposition::Qualified;
		if (Source.Evaluation.Scores)
		{
			Row.Score = Source.Evaluation.Scores->Adjusted;
		}
	};
	for (int32 Index : Result.RankOrder)
	{
		AppendRow(Index);
	}
	for (int32 Index = 0; Index < Result.Rows.Num(); ++Index)
	{
		AppendRow(Index);
	}
	if (Selection)
	{
		const FUtilityCandidateKey& Key = Selection->Key;
		const FOptionDisplay* Label = Labels.Find(Key.OptionId);
		View.Winner = Label ? Label->Option : GetOptionDisplay(Asset, Cooked, Key.OptionId).Option;
		if (Key.SubjectId != FUtilityCandidateKey::NoSubject)
		{
			View.Winner = FText::Format(NSLOCTEXT("NexusUtilityPreview", "WinnerTarget", "{0} · target {1}"),
				View.Winner, FText::AsNumber(Key.SubjectId));
		}
		View.WinnerReason = DescribeSelection(Selection->Reason);
		View.WinnerScore = Selection->AdjustedScore;
	}
	else
	{
		View.WinnerReason = NSLOCTEXT("NexusUtilityPreview", "NoWinner", "The evaluator did not select an option.");
	}
	return View;
}
}
