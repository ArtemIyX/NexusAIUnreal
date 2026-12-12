#pragma once

#include "Utility/UtilityChoiceIdentity.h"
#include "Utility/UtilityOptionCooldown.h"
#include "Utility/UtilityRuntimeTarget.h"
#include <span>

namespace Nexus::Utility
{
struct FUtilityRuntimeInput
{
	const FUtilityFactSnapshot* Agent = nullptr;
	std::span<const FUtilityRuntimeTarget> Targets;
	bool bHasTargetSnapshot = false;
	FUtilityTick Tick = 0;
	std::uint64_t Seed = 0;
	FUtilityChoiceIdentity Current;
	FUtilityTick Entered = 0;
	std::span<const FUtilityOptionCooldown> Cooldowns;
};
}
