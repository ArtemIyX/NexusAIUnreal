#pragma once

#include "Utility/Profile/UtilityGateClause.h"
#include "Utility/Profile/UtilityGateMode.h"
#include "Utility/Profile/UtilityProfileConsideration.h"
#include "Utility/Profile/UtilityTargetBinding.h"

namespace Nexus::Utility
{
struct FUtilityProfileOption
{
	FUtilityOptionId Id = 0;
	std::uint32_t BucketId = 0;
	std::uint32_t HfsmStateId = 0;
	FUtilityValue Weight = 1.0F;
	FUtilityValue MinWeight = 0.0F;
	FUtilityValue MaxWeight = 1.0F;
	bool bIsWeightLocked = false;
	std::uint32_t MinimumTicks = 0;
	std::uint32_t CooldownTicks = 0;
	FUtilityValue Inertia = 0.0F;
	EUtilityTargetBinding Target = EUtilityTargetBinding::None;
	std::uint32_t PersonalityFactId = 0;
	FUtilityValue MinPersonalityMultiplier = 1.0F;
	FUtilityValue MaxPersonalityMultiplier = 1.0F;
	EUtilityGateMode Gate = EUtilityGateMode::Always;
	std::uint8_t ClauseCount = 0;
	std::uint8_t ConsiderationCount = 0;
	std::array<FUtilityGateClause, FUtilityProfileLimits::MaxGateClauses> Clauses{};
	std::array<FUtilityProfileConsideration, FUtilityProfileLimits::MaxConsiderations> Considerations{};
};
}
