#pragma once

#include "Utility/Data/Structs/UtilityBucket.h"

namespace Nexus::Utility
{
struct FUtilityPreparedBucket
{
	FUtilityBucket Rule;
	FUtilityIndex FirstCandidate = 0;
	FUtilityIndex CandidateCount = 0;
};
}
