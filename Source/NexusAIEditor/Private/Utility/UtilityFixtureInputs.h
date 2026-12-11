#pragma once

#include "Utility/UtilityRuntimeEvaluator.h"

namespace Nexus::Utility
{
struct FUtilityFixtureInputs
{
	FUtilityFactSnapshot Agent;
	std::array<FUtilityRuntimeTarget, FUtilityRuntimeEvaluator::MaxTargets> TargetStorage;
	std::array<FUtilityOptionCooldown, FUtilityProfileLimits::MaxOptions> CooldownStorage;
	FUtilityIndex TargetCount = 0;
	FUtilityIndex CooldownCount = 0;
	FUtilityChoiceIdentity Current;
};
}
