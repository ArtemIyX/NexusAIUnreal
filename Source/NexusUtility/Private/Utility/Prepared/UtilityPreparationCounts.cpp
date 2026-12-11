#include "../Data/Structs/UtilityPreparationCounts.h"

#include "../Data/Structs/UtilityPreparedCurveReference.h"
#include "../Data/Structs/UtilityPreparedData.h"
#include "Utility/Data/Structs/UtilityCandidate.h"
#include "Utility/Data/Structs/UtilityConsideration.h"
#include "Utility/Data/Structs/UtilityRequest.h"
#include "Utility/Prepared/UtilityPreparationLimits.h"

namespace Nexus::Utility
{
std::optional<FUtilityValidationFailure> FUtilityPreparationCounts::Measure(const FUtilityRequest& Request) noexcept
{
	using FLimits = FUtilityPreparationLimits;
	if (Request.Buckets.size() > FLimits::MaxBuckets)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedBucketLimit};
	}
	if (Request.Candidates.size() > FLimits::MaxCandidates)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedCandidateLimit};
	}

	for (FUtilityIndex CandidateIndex = 0; CandidateIndex < Request.Candidates.size(); ++CandidateIndex)
	{
		const FUtilityCandidate& Candidate = Request.Candidates[CandidateIndex];
		if (Candidate.Considerations.size() > FUtilityCandidate::MaxConsiderations)
		{
			// The static validator reports this shape error in its usual order.
			continue;
		}
		Values += Candidate.Considerations.size();
		for (FUtilityIndex Index = 0; Index < Candidate.Considerations.size(); ++Index)
		{
			const FUtilityIndex Count = Candidate.Considerations[Index].CurveSamples.size();
			if (Count > FLimits::MaxSamplesPerCurve || Count > FLimits::MaxReferencedSamples - Samples)
			{
				return FUtilityValidationFailure{EUtilityValidationReason::PreparedCurveSampleLimit, CandidateIndex, Index};
			}
			Samples += Count;
			Curves += Count != 0;
		}
	}

	// All operands are capped before multiplication. Widen independently of the platform index type.
	const std::uint64_t Bytes = sizeof(FUtilityPreparedData)
		+ static_cast<std::uint64_t>(Request.Buckets.size()) * sizeof(FUtilityPreparedBucket)
		+ static_cast<std::uint64_t>(Request.Candidates.size()) * (sizeof(FUtilityPreparedCandidate) + sizeof(FUtilityIndex))
		+ static_cast<std::uint64_t>(Values) * sizeof(FUtilityPreparedConsideration)
		+ static_cast<std::uint64_t>(Curves) * sizeof(FUtilityPreparedCurveReference)
		+ static_cast<std::uint64_t>(Samples) * sizeof(FUtilityValue);
	if (Bytes > FLimits::MaxPreparationBytes)
	{
		return FUtilityValidationFailure{EUtilityValidationReason::PreparedByteLimit};
	}
	return std::nullopt;
}
}
