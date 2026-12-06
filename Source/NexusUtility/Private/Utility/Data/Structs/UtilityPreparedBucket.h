#pragma once

#include "Utility/Data/Structs/UtilityBucket.h"

namespace NexusUtility
{
struct FUtilityPreparedBucket
{
	FUtilityBucket Rule;
	FUtilityIndex FirstCandidate = 0;
	FUtilityIndex CandidateCount = 0;
};
}
