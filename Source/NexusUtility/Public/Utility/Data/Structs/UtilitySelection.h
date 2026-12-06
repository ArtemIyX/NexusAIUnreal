#pragma once

#include "Utility/Data/Structs/UtilityCandidateKey.h"
#include "Utility/Data/Enums/UtilitySelectionReason.h"

namespace Nexus::Utility
{
struct FUtilitySelection
{
	FUtilityCandidateKey Key;
	FUtilityBucketRank Rank = 0;
	FUtilityScore AdjustedScore = 0.0;
	EUtilitySelectionReason Reason = EUtilitySelectionReason::BestScore;
};
}
