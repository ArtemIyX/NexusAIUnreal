#include "UtilityPreparedEvaluation.h"

#include "../UtilityRequestValidator.h"
#include "../UtilitySelectionPolicy.h"
#include "../Data/Structs/UtilityPreparedData.h"
#include "Utility/Data/Structs/UtilityCandidateState.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"

namespace Nexus::Utility
{
void FUtilityPreparedEvaluation::Run(
	const FUtilityPreparedData& Data, std::span<const FUtilityPreparedInput> Inputs, std::span<FUtilityResult> Results)
{
	FLanes Lanes{};
	for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
	{
		Results[Index] = {};
		const FUtilityPreparedInput& Input = Inputs[Index];
		if (const std::optional<FUtilityValidationFailure> Failure = Validate(Data, Input))
		{
			Results[Index] = {EUtilityResultStatus::InvalidRequest, std::nullopt, Failure};
			continue;
		}

		FUtilityPreparedLane& Lane = Lanes[Index];
		Lane.Input = &Input;
		if (Input.Commitment)
		{
			Lane.IncumbentIndex = FindCandidate(Data, Input.Commitment->CurrentKey);
		}
		// Pre-score incumbents even in lower buckets so preemption and commitment use their true eligibility.
		if (Lane.IncumbentIndex)
		{
			FUtilityPreparedWork::FMask Selected{};
			Selected[Index] = true;
			FUtilityPreparedScorer::Score(Data, Lanes, *Lane.IncumbentIndex, Selected);
		}
	}

	for (const FUtilityPreparedBucket& Bucket : Data.Buckets)
	{
		FUtilityPreparedWork::FMask Active{};
		bool bHasActiveLane = false;
		for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
		{
			const FUtilityPreparedLane& Lane = Lanes[Index];
			Active[Index] =
				Lane.Input && (!Lane.Input->Diagnostics.empty() || !Lane.Best || Lane.Best->Rank <= Bucket.Rule.Rank);
			bHasActiveLane |= Active[Index];
		}
		if (!bHasActiveLane)
		{
			break;
		}
		EvaluateBucket(Data, Bucket, Lanes, Active);
	}

	for (FUtilityIndex Index = 0; Index < Inputs.size(); ++Index)
	{
		FUtilityPreparedLane& Lane = Lanes[Index];
		if (!Lane.Best)
		{
			continue;
		}
		if (Lane.Incumbent)
		{
			Lane.Best = FUtilitySelectionPolicy::ApplyCommitment(*Lane.Best, *Lane.Incumbent, *Lane.Input->Commitment);
		}
		Results[Index] = {EUtilityResultStatus::Selected, Lane.Best};
	}
}

void FUtilityPreparedEvaluation::EvaluateBucket(const FUtilityPreparedData& Data, const FUtilityPreparedBucket& Bucket,
	FLanes& Lanes, const FUtilityPreparedWork::FMask& Active)
{
	for (FUtilityIndex Offset = 0; Offset < Bucket.CandidateCount; ++Offset)
	{
		const FUtilityIndex CandidateIndex = Data.BucketOrder[Bucket.FirstCandidate + Offset];
		const FUtilityPreparedCandidate& Candidate = Data.Candidates[CandidateIndex];
		FUtilityPreparedWork::FMask Selected{};
		bool bHaveSelectedCandidate = false;
		bool bCanStopBucket = true;
		for (FUtilityIndex Index = 0; Index < FUtilityPreparedWork::LaneCount; ++Index)
		{
			if (!Active[Index])
			{
				continue;
			}

			const FUtilityPreparedLane& Lane = Lanes[Index];
			const bool bHasDiagnostics = !Lane.Input->Diagnostics.empty();
			const FUtilityScore Required =
				Lane.Best && Lane.Best->Rank == Bucket.Rule.Rank ? Lane.Best->AdjustedScore : Bucket.Rule.Threshold;
			// Keep exact score ties. A candidate with the same upper bound may have a better key.
			const bool bCanCompete = bHasDiagnostics || (Candidate.Weight > 0.0 && Candidate.Weight >= Required);
			bCanStopBucket &= !bCanCompete;
			Selected[Index] = bCanCompete && Lane.IncumbentIndex != CandidateIndex;
			bHaveSelectedCandidate |= Selected[Index];
		}
		if (bCanStopBucket)
		{
			break;
		}
		if (bHaveSelectedCandidate)
		{
			FUtilityPreparedScorer::Score(Data, Lanes, CandidateIndex, Selected);
		}
	}
}

std::optional<FUtilityValidationFailure> FUtilityPreparedEvaluation::Validate(
	const FUtilityPreparedData& Data, const FUtilityPreparedInput& Input)
{
	if (!Input.Diagnostics.empty() && Input.Diagnostics.size() != Data.Candidates.size())
	{
		return FUtilityValidationFailure{EUtilityValidationReason::DiagnosticsLength};
	}
	if (Input.Candidates.size() != Data.Candidates.size())
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedCandidateCount};
	}
	if (Input.Values.size() != Data.Considerations.size())
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedValueCount};
	}
	return FUtilityRequestValidator::ValidateCommitment(Input.Commitment ? &*Input.Commitment : nullptr);
}

std::optional<FUtilityIndex> FUtilityPreparedEvaluation::FindCandidate(
	const FUtilityPreparedData& Data, const FUtilityCandidateKey& Key)
{
	FUtilityIndex First = 0;
	FUtilityIndex Last = Data.Candidates.size();
	while (First < Last)
	{
		const FUtilityIndex Middle = First + (Last - First) / 2;
		if (Data.Candidates[Middle].Key < Key)
		{
			First = Middle + 1;
		}
		else
		{
			Last = Middle;
		}
	}

	if (First < Data.Candidates.size() && Data.Candidates[First].Key == Key)
	{
		return First;
	}
	return std::nullopt;
}
}
