#pragma once

#include "Utility/UtilityRuntimeEvaluator.h"

namespace Nexus::Utility
{
struct FUtilityAgentEvaluationInputs
{
	FUtilityFactSnapshot Agent;
	std::array<FUtilityRuntimeTarget, FUtilityRuntimeEvaluator::MaxTargets> TargetStorage;
	FUtilityIndex TargetCount = 0;
	bool bHasTargetFrame = false;

	[[nodiscard]] std::span<const FUtilityRuntimeTarget> GetTargets() const noexcept
	{
		return std::span{TargetStorage}.first(TargetCount);
	}
};
}
