#pragma once

#include "Utility/Profile/UtilityProfileSettings.h"

namespace Nexus::Utility
{
struct FUtilityProfileHeader
{
	FUtilityProfileSettings Settings;
	std::uint32_t FactCount = 0;
	std::uint32_t BucketCount = 0;
	std::uint32_t OptionCount = 0;
};
}
