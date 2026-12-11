#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefCoverageKind : std::uint8_t
{
	Unknown,
	Occluded,
	Observed,
	ConfirmedEmpty
};
}
