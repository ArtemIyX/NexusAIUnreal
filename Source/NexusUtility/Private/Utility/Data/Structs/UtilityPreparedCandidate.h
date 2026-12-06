#pragma once

#include "Utility/Data/Structs/UtilityCandidateKey.h"

namespace Nexus::Utility
{
struct FUtilityPreparedCandidate
{
	FUtilityCandidateKey Key;
	FUtilityIndex Bucket = 0;
	FUtilityIndex FirstValue = 0;
	FUtilityIndex ValueCount = 0;
	FUtilityScore Weight = 0.0;
	FUtilityScore Compensation = 0.0;
};
}
