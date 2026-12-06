#pragma once

#include "UtilityPreparedBucket.h"
#include "UtilityPreparedCandidate.h"
#include "UtilityPreparedConsideration.h"

#include <vector>

namespace Nexus::Utility
{
struct FUtilityPreparedData
{
	std::vector<FUtilityPreparedBucket> Buckets;
	std::vector<FUtilityPreparedCandidate> Candidates;
	std::vector<FUtilityIndex> BucketOrder;
	std::vector<FUtilityPreparedConsideration> Considerations;
	std::vector<FUtilityValue> CurveSamples;
};
}
