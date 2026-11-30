#pragma once

#include "Utility/UtilityBucket.h"

namespace NexusUtility
{
struct FUtilityPreparedBucket
{
	FUtilityBucket Rule;
	FUtilityIndex FirstCandidate = 0;
	FUtilityIndex CandidateCount = 0;
};
}
