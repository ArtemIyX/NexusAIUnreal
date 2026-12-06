#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityBucket
{
	FUtilityBucketRank Rank = 0;
	FUtilityScore Threshold = 0.0; // Inclusive for positive adjusted scores, on the [0, 2] scale.
};
}
