#pragma once

#include "UtilityAgentRecordedTarget.h"

namespace Nexus::Utility
{
struct FUtilityAgentTargetFrame
{
	static constexpr FUtilityIndex MaxTargetInput = 16;

	std::array<FUtilityAgentRecordedTarget, MaxTargetInput> Targets;
	FUtilityIndex Count = 0;
	std::uint64_t Sequence = 0;
};
}
