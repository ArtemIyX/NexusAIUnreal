#pragma once

#include "Utility/Profile/UtilitySelectionMode.h"
#include "Utility/UtilityTypes.h"

namespace Nexus::Utility
{
struct FUtilityProfileSettings
{
	std::uint32_t Id = 0;
	FUtilityOptionId FallbackOptionId = 0;
	std::uint32_t LayoutAbi = 0;
	std::uint64_t LayoutHash = 0;
	FUtilityValue SwitchMargin = 0.0F;
	EUtilitySelectionMode Selection = EUtilitySelectionMode::Best;
	std::uint8_t TopCount = 1;
	FUtilityValue TopWindow = 0.0F;
};
}
