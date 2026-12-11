#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityRejection : std::uint8_t
{
	None,
	TargetUnavailable,
	NoTarget,
	StaleTarget,
	IncompatibleTargetFacts,
	GateRejected,
	MissingFact,
	MissingPersonality,
	Cooldown,
};
}
