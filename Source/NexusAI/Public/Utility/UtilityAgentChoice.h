#pragma once

#include "Utility/UtilityChoiceIdentity.h"

namespace Nexus::Utility
{
struct FUtilityAgentChoice
{
	FUtilityChoiceIdentity Identity;
	std::uint32_t HfsmBinding = 0;
	std::uint64_t Revision = 0;
	FUtilityTick Entered = 0;
	[[nodiscard]] bool operator==(const FUtilityAgentChoice&) const = default;
};
}
