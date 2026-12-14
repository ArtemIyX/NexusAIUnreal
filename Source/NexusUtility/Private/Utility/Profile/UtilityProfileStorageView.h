#pragma once

#include "Utility/Profile/UtilityProfileDefinition.h"

namespace Nexus::Utility
{
struct FUtilityProfileStorageView
{
	std::span<FUtilityProfileFact> Facts;
	std::span<FUtilityProfileBucket> Buckets;
	std::span<FUtilityProfileOption> Options;
};
}
