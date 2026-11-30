#pragma once

#include "Utility/UtilityCandidateKey.h"
#include "Utility/UtilitySelectionReason.h"

namespace NexusUtility
{
struct FUtilitySelection
{
	FUtilityCandidateKey Key;
	FUtilityBucketRank Rank = 0;
	FUtilityScore AdjustedScore = 0.0;
	EUtilitySelectionReason Reason = EUtilitySelectionReason::BestScore;
};
}
