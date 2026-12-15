#include "UtilityEditorText.h"
#include "Utility/UtilityFixtureRunner.h"

namespace Nexus::Utility
{
FString FUtilityEditorText::Preview(const FUtilityEditorPreview& State)
{
	const FUtilityFixtureResult& Result = State.Fixture;
	FString Out = FString::Printf(TEXT("Profile %u · %s"), Result.ProfileId, FUtilityFixtureRunner::Describe(Result.Outcome));
	if (State.Profile)
	{
		Out += FString::Printf(TEXT(" · cooked revision %llu"), State.Profile->GetCooked().GetRevision());
	}
	if (Result.Error)
	{
		Out += FString::Printf(TEXT("\nValidation code %u · ID %u"), static_cast<unsigned>(Result.Error.Status), Result.Error.Id);
	}
	if (const std::optional<FUtilitySelection>& Choice = Result.Decision.Evaluation.Selection)
	{
		Out += FString::Printf(TEXT("\nSelected option %u · target %u · %s · %.9g\n"), Choice->Key.OptionId,
			Choice->Key.SubjectId, Describe(Choice->Reason), Choice->AdjustedScore);
	}
	AppendMargin(Result.SmallestMargin, Out);
	if (!Result.RankOrder.IsEmpty())
	{
		Out += TEXT("\nRanking");
		for (int32 Index : Result.RankOrder)
		{
			AppendRow(Result.Rows[Index], Out);
		}
	}
	bool bHasRejections = false;
	for (const FUtilityFixtureRow& Row : Result.Rows)
	{
		if (Row.Evaluation.Disposition != EUtilityCandidateDisposition::Qualified)
		{
			if (!bHasRejections)
			{
				Out += TEXT("\n\nWhy not");
				bHasRejections = true;
			}
			AppendRow(Row, Out);
		}
	}
	return Out;
}

FString FUtilityEditorText::Fixtures(const FUtilityFixtureReport& Report)
{
	FString Out = FString::Printf(TEXT("Fixture set %d · profile %u · %s"), Report.SetId, Report.ProfileId,
		FUtilityFixtureRunner::Describe(Report.Outcome));
	for (const FUtilityFixtureResult& Result : Report.Fixtures)
	{
		Out += FString::Printf(TEXT("\nFixture %d · %s"), Result.FixtureId, FUtilityFixtureRunner::Describe(Result.Outcome));
		if (const std::optional<FUtilitySelection>& Selection = Result.Decision.Evaluation.Selection)
		{
			Out += FString::Printf(TEXT(" · selected %u/%u"), Selection->Key.OptionId, Selection->Key.SubjectId);
		}
		AppendMargin(Result.SmallestMargin, Out);
	}
	return Out;
}

FString FUtilityEditorText::Fit(const FUtilityFitResult& Proposal)
{
	FString Out = FString::Printf(TEXT("%s · %lld steps"), Describe(Proposal.Status), Proposal.Steps);
	if (Proposal.Reason != EUtilityFitReason::None)
	{
		Out += FString::Printf(TEXT(" · %s"), Describe(Proposal.Reason));
	}
	if (Proposal.bIsConflictReductionCapped)
	{
		Out += TEXT("\nConflict subset reduction reached its work limit.");
	}
	if (Proposal.Status == EUtilityFitStatus::VerifiedProposal)
	{
		Out += FString::Printf(TEXT("\nModeled minimum log slack %.9g"), Proposal.ModeledMinimumLogSlack);
		Out += TEXT("\nWeight changes");
		for (const FUtilityFitWeight& Weight : Proposal.Weights)
		{
			if (Weight.Before != Weight.Proposed)
			{
				Out += FString::Printf(TEXT("\nOption %u · %.9g → %.9g"), Weight.OptionId, Weight.Before, Weight.Proposed);
			}
		}
	}
	for (const FUtilityFitScenario& Scenario : Proposal.Scenarios)
	{
		Out += FString::Printf(TEXT("\nFixture %d/%d · %s"), Scenario.SetId, Scenario.FixtureId, FUtilityFixtureRunner::Describe(Scenario.Outcome));
		if (Scenario.Reason != EUtilityFitReason::None)
		{
			Out += FString::Printf(TEXT(" · %s"), Describe(Scenario.Reason));
		}
		AppendMargin(Scenario.SmallestMargin, Out);
	}
	return Out;
}

void FUtilityEditorText::AppendRow(const FUtilityFixtureRow& Row, FString& Out)
{
	Out += FString::Printf(TEXT("\nOption %u · target %u · rank %d · %s"), Row.Input.Key.OptionId,
		Row.Input.Key.SubjectId, static_cast<int32>(Row.Rank), FUtilityFixtureRunner::Describe(Row));
	if (Row.Evaluation.Scores)
	{
		Out += FString::Printf(TEXT(" · adjusted %.9g"), Row.Evaluation.Scores->Adjusted);
	}
}

void FUtilityEditorText::AppendMargin(std::optional<double> Margin, FString& Out)
{
	if (Margin)
	{
		Out += FString::Printf(TEXT(" · relative margin %.9g"), *Margin);
	}
}

const TCHAR* FUtilityEditorText::Describe(EUtilitySelectionReason Reason)
{
	switch (Reason)
	{
	case EUtilitySelectionReason::BestScore: return TEXT("score or seeded selection");
	case EUtilitySelectionReason::HigherRank: return TEXT("higher rank");
	case EUtilitySelectionReason::MinimumDuration: return TEXT("minimum duration");
	case EUtilitySelectionReason::SwitchMargin: return TEXT("switch margin");
	}
	return TEXT("selection");
}

const TCHAR* FUtilityEditorText::Describe(EUtilityFitStatus Status)
{
	switch (Status)
	{
	case EUtilityFitStatus::Invalid: return TEXT("Invalid fit");
	case EUtilityFitStatus::StructuralConflict: return TEXT("Structural conflict");
	case EUtilityFitStatus::Infeasible: return TEXT("Fit model infeasible");
	case EUtilityFitStatus::Capped: return TEXT("Fit could not verify a proposal");
	case EUtilityFitStatus::VerifiedProposal: return TEXT("Verified proposal");
	}
	return TEXT("Unknown fit result");
}

const TCHAR* FUtilityEditorText::Describe(EUtilityFitReason Reason)
{
	switch (Reason)
	{
	case EUtilityFitReason::None: return TEXT("");
	case EUtilityFitReason::InvalidProfile: return TEXT("invalid profile");
	case EUtilityFitReason::InvalidSet: return TEXT("invalid fixture set");
	case EUtilityFitReason::InvalidFixture: return TEXT("invalid fixture");
	case EUtilityFitReason::MissingCandidate: return TEXT("missing candidate");
	case EUtilityFitReason::GateOrMissingInput: return TEXT("gate rejected or input missing");
	case EUtilityFitReason::Cooldown: return TEXT("cooldown");
	case EUtilityFitReason::ZeroCoefficient: return TEXT("zero coefficient");
	case EUtilityFitReason::LockedZero: return TEXT("locked zero");
	case EUtilityFitReason::RankOrder: return TEXT("rank order");
	case EUtilityFitReason::Threshold: return TEXT("activation threshold");
	case EUtilityFitReason::Commitment: return TEXT("commitment");
	case EUtilityFitReason::ScoreMargin: return TEXT("score margin");
	case EUtilityFitReason::ConflictingConstraints: return TEXT("conflicting fit constraints");
	case EUtilityFitReason::WorkLimit: return TEXT("work limit");
	case EUtilityFitReason::RuntimeVerification: return TEXT("runtime verification");
	case EUtilityFitReason::AllocationFailure: return TEXT("allocation failed");
	}
	return TEXT("unknown fit reason");
}

const TCHAR* FUtilityEditorText::Describe(EUtilityFitApplyStatus Status)
{
	switch (Status)
	{
	case EUtilityFitApplyStatus::Applied: return TEXT("Proposal applied. Save to persist the profile.");
	case EUtilityFitApplyStatus::Stale: return TEXT("The profile or fixture set changed. Fit again.");
	case EUtilityFitApplyStatus::InvalidProposal: return TEXT("Proposal is no longer valid.");
	case EUtilityFitApplyStatus::TransactionUnavailable: return TEXT("An editor transaction is unavailable.");
	case EUtilityFitApplyStatus::PublicationFailed: return TEXT("The cooked revision could not be published.");
	}
	return TEXT("Unknown Apply result.");
}
}
