#pragma once

#include "UtilityPreparedScorer.h"
#include "Utility/Data/Structs/UtilityPreparedInput.h"
#include "Utility/Data/Structs/UtilityResult.h"

namespace Nexus::Utility
{
struct FUtilityPreparedData;
struct FUtilityPreparedBucket;

class FUtilityPreparedEvaluation
{
public:
	static void Run(const FUtilityPreparedData& Data, std::span<const FUtilityPreparedInput> Inputs,
		std::span<FUtilityResult> Results);

private:
	using FLanes = FUtilityPreparedScorer::FLanes;

	static void EvaluateBucket(const FUtilityPreparedData& Data, const FUtilityPreparedBucket& Bucket, FLanes& Lanes,
		const FUtilityPreparedWork::FMask& Active);
	[[nodiscard]] static std::optional<FUtilityValidationFailure> Validate(
		const FUtilityPreparedData& Data, const FUtilityPreparedInput& Input);
	[[nodiscard]] static std::optional<FUtilityIndex> FindCandidate(
		const FUtilityPreparedData& Data, const FUtilityCandidateKey& Key);
};
}
