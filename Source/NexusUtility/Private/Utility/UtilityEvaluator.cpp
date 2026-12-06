#include "Utility/UtilityEvaluator.h"

#include "UtilityCandidateScorer.h"
#include "UtilityRequestValidator.h"
#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "UtilitySelectionPolicy.h"

namespace Nexus::Utility
{
FUtilityResult FUtilityEvaluator::Evaluate(const FUtilityRequest& Request)
{
	const std::optional<FUtilityValidationFailure> Failure = FUtilityRequestValidator::Validate(Request);
	if (Failure)
	{
		return {EUtilityResultStatus::InvalidRequest, std::nullopt, Failure};
	}

	std::optional<FUtilitySelection> Best;
	std::optional<FUtilitySelection> Incumbent;
	for (FUtilityIndex Index = 0; Index < Request.Candidates.size(); ++Index)
	{
		const FUtilityCandidate& Candidate = Request.Candidates[Index];
		const FUtilityBucket& Bucket = Request.Buckets[Candidate.BucketIndex];
		const bool bIsIncumbent = Request.Commitment && Candidate.Key == Request.Commitment->CurrentKey;
		const FUtilityValue InertiaBonus = bIsIncumbent ? Request.Commitment->InertiaBonus : 0.0F;
		const FUtilityCandidateDiagnostic Diagnostic = FUtilityCandidateScorer::Score(Candidate, Bucket, InertiaBonus);

		if (!Request.Diagnostics.empty())
		{
			Request.Diagnostics[Index] = Diagnostic;
		}
		if (Diagnostic.Disposition != EUtilityCandidateDisposition::Qualified)
		{
			continue;
		}

		const FUtilitySelection Qualified{Candidate.Key, Bucket.Rank, Diagnostic.Scores->Adjusted};
		if (!Best || FUtilitySelectionPolicy::IsBetter(Qualified, *Best))
		{
			Best = Qualified;
		}
		if (bIsIncumbent)
		{
			Incumbent = Qualified;
		}
	}

	if (!Best)
	{
		return {};
	}
	if (Incumbent && Request.Commitment)
	{
		Best = FUtilitySelectionPolicy::ApplyCommitment(*Best, *Incumbent, *Request.Commitment);
	}
	return {EUtilityResultStatus::Selected, Best};
}
}
