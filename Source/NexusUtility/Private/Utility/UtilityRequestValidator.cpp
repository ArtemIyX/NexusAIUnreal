#include "UtilityRequestValidator.h"

#include "Utility/Data/Structs/UtilityBucket.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityCandidateDiagnostic.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"

#include <cmath>

namespace Nexus::Utility
{
std::optional<FUtilityValidationFailure> FUtilityRequestValidator::Validate(const FUtilityRequest& Request)
{
	if (!Request.Diagnostics.empty() && Request.Diagnostics.size() != Request.Candidates.size())
	{
		return FUtilityValidationFailure{EUtilityValidationReason::DiagnosticsLength};
	}

	const std::optional<FUtilityValidationFailure> BucketFailure = ValidateBuckets(Request);
	if (BucketFailure)
	{
		return BucketFailure;
	}

	const FUtilityCommitment* Commitment = Request.Commitment ? &*Request.Commitment : nullptr;
	if (const std::optional<FUtilityValidationFailure> Failure = ValidateCommitment(Commitment))
	{
		return Failure;
	}
	return ValidateCandidates(Request);
}

std::optional<FUtilityValidationFailure> FUtilityRequestValidator::ValidateCommitment(
	const FUtilityCommitment* Commitment)
{
	if (!Commitment)
	{
		return std::nullopt;
	}
	if (!std::isfinite(Commitment->InertiaBonus) || Commitment->InertiaBonus < 0.0F || Commitment->InertiaBonus > 1.0F)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::InertiaBonus};
	}
	if (!std::isfinite(Commitment->SwitchMargin) || Commitment->SwitchMargin < 0.0F || Commitment->SwitchMargin > 1.0F)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::SwitchMargin};
	}
	return std::nullopt;
}

std::optional<FUtilityValidationFailure> FUtilityRequestValidator::ValidateBuckets(const FUtilityRequest& Request)
{
	constexpr FUtilityScore MaxAdjustedScore = 2.0;

	for (FUtilityIndex Index = 0; Index < Request.Buckets.size(); ++Index)
	{
		const FUtilityBucket& Bucket = Request.Buckets[Index];
		if (Index > 0 && Request.Buckets[Index - 1].Rank <= Bucket.Rank)
		{
			return FUtilityValidationFailure{EUtilityValidationReason::BucketRankOrder, Index};
		}
		if (!std::isfinite(Bucket.Threshold) || Bucket.Threshold < 0.0 || Bucket.Threshold > MaxAdjustedScore)
		{
			return FUtilityValidationFailure{EUtilityValidationReason::BucketThreshold, Index};
		}
	}

	return std::nullopt;
}

std::optional<FUtilityValidationFailure> FUtilityRequestValidator::ValidateCandidates(const FUtilityRequest& Request)
{
	for (FUtilityIndex Index = 0; Index < Request.Candidates.size(); ++Index)
	{
		const FUtilityCandidate& Candidate = Request.Candidates[Index];
		if (Index > 0 && Request.Candidates[Index - 1].Key >= Candidate.Key)
		{
			return FUtilityValidationFailure{EUtilityValidationReason::CandidateKeyOrder, Index};
		}
		if (Candidate.BucketIndex >= Request.Buckets.size())
		{
			return FUtilityValidationFailure{EUtilityValidationReason::BucketIndex, Index};
		}
		if (!std::isfinite(Candidate.Weight) || Candidate.Weight < 0.0F || Candidate.Weight > 1.0F)
		{
			return FUtilityValidationFailure{EUtilityValidationReason::Weight, Index};
		}

		const std::optional<FUtilityValidationFailure> Failure = ValidateConsiderations(Candidate, Index);
		if (Failure)
		{
			return Failure;
		}
	}

	return std::nullopt;
}

std::optional<FUtilityValidationFailure> FUtilityRequestValidator::ValidateConsiderations(
	const FUtilityCandidate& Candidate, FUtilityIndex CandidateIndex)
{
	if (Candidate.Considerations.size() > FUtilityCandidate::MaxConsiderations)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::ConsiderationCount, CandidateIndex};
	}

	for (FUtilityIndex Index = 0; Index < Candidate.Considerations.size(); ++Index)
	{
		const std::optional<FUtilityValidationFailure> Failure =
			ValidateConsideration(Candidate.Considerations[Index], CandidateIndex, Index);
		if (Failure)
		{
			return Failure;
		}
	}

	return std::nullopt;
}

std::optional<FUtilityValidationFailure> FUtilityRequestValidator::ValidateConsideration(
	const FUtilityConsideration& Consideration, FUtilityIndex CandidateIndex, FUtilityIndex ConsiderationIndex)
{
	constexpr FUtilityIndex MinimumCurveSampleCount = 2;

	if (!std::isfinite(Consideration.Min) || !std::isfinite(Consideration.Max)
		|| Consideration.Min >= Consideration.Max)
	{
		return FUtilityValidationFailure{
			EUtilityValidationReason::ConsiderationBounds, CandidateIndex, ConsiderationIndex};
	}
	if (!Consideration.CurveSamples.empty() && Consideration.CurveSamples.size() < MinimumCurveSampleCount)
	{
		return FUtilityValidationFailure{
			EUtilityValidationReason::CurveSampleCount, CandidateIndex, ConsiderationIndex};
	}

	for (FUtilityIndex SampleIndex = 0; SampleIndex < Consideration.CurveSamples.size(); ++SampleIndex)
	{
		const FUtilityValue Sample = Consideration.CurveSamples[SampleIndex];
		if (!std::isfinite(Sample) || Sample < 0.0F || Sample > 1.0F)
		{
			return FUtilityValidationFailure{
				EUtilityValidationReason::CurveSampleValue, CandidateIndex, ConsiderationIndex, SampleIndex};
		}
	}

	return std::nullopt;
}
}
