#pragma once

#include "Utility/Data/Structs/UtilityCandidateKey.h"

#include <span>

namespace Nexus::Utility
{
struct FUtilityConsideration;

struct FUtilityCandidate
{
	static constexpr FUtilityIndex MaxConsiderations = 5;

	FUtilityCandidateKey Key;
	FUtilityIndex BucketIndex = 0;
	bool bIsEligible = false;
	bool bIsOnCooldown = false;
	FUtilityValue Weight = 1.0F;
	std::span<const FUtilityConsideration> Considerations; // Empty gives a constant preference.
};
}
