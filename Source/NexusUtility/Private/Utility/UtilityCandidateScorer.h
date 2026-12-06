#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityBucket;
struct FUtilityCandidate;
struct FUtilityCandidateDiagnostic;
struct FUtilityConsideration;

class FUtilityCandidateScorer
{
public:
	[[nodiscard]] static FUtilityCandidateDiagnostic Score(
		const FUtilityCandidate& Candidate, const FUtilityBucket& Bucket, FUtilityValue InertiaBonus);

private:
	[[nodiscard]] static FUtilityScore ScoreBase(const FUtilityCandidate& Candidate);
	[[nodiscard]] static FUtilityScore SampleConsideration(const FUtilityConsideration& Consideration);
};
}
