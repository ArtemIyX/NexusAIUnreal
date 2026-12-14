#pragma once

#include "Utility/Profile/UtilityProfileBucket.h"
#include "Utility/Profile/UtilityProfileFact.h"
#include "Utility/Profile/UtilityProfileOption.h"
#include "Utility/Profile/UtilityProfileSettings.h"
#include <span>

namespace Nexus::Utility
{
struct FUtilityProfileDefinition
{
	FUtilityProfileSettings Settings;
	std::span<const FUtilityProfileFact> Facts;
	std::span<const FUtilityProfileBucket> Buckets;
	std::span<const FUtilityProfileOption> Options;
};
}
