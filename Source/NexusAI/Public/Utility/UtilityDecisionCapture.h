#pragma once

#if WITH_EDITOR
#include "Utility/UtilityRuntimeEvaluator.h"

namespace Nexus::Utility
{
struct NEXUSAI_API FUtilityDecisionCapture
{
	FUtilityRuntimeProfileLease Profile;
	FUtilityFactSnapshot Agent;
	std::array<FUtilityRuntimeTarget, FUtilityRuntimeEvaluator::MaxTargets> Targets;
	std::array<FUtilityOptionCooldown, FUtilityProfileLimits::MaxOptions> Cooldowns;
	FUtilityRuntimeResult Result;
	FUtilityChoiceIdentity Current;
	FUtilityTick Entered = 0;
	FUtilityTick Tick = 0;
	std::uint64_t Seed = 0;
	FUtilityIndex TargetCount = 0;
	FUtilityIndex CooldownCount = 0;
	bool bHasTargetFrame = false;

	// Views are valid only for the lifetime of this owned capture.
	[[nodiscard]] FUtilityRuntimeInput MakeInput() const noexcept;
	void Record(const FUtilityRuntimeProfileLease& Revision, const FUtilityRuntimeInput& Input,
		const FUtilityRuntimeResult& Evaluated) noexcept;
};
}
#endif
