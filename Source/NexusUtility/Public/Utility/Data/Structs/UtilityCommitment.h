#pragma once

#include "Utility/Data/Structs/UtilityCandidateKey.h"

namespace Nexus::Utility
{
struct FUtilityCommitment
{
	FUtilityCandidateKey CurrentKey;
	// Both durations use the caller's simulation ticks.
	FUtilityTick ElapsedTicks = 0;
	FUtilityTick MinimumTicks = 0;
	FUtilityValue InertiaBonus = 0.0F;
	FUtilityValue SwitchMargin = 0.0F;
};
}
