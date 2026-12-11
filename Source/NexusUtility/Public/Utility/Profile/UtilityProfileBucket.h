#pragma once

#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityProfileBucket
{
	std::uint32_t Id = 0;
	FUtilityBucketRank Rank = 0;
	FUtilityScore Threshold = 0.0;
};
}
