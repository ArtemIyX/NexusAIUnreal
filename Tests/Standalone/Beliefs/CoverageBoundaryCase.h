#pragma once

#include <cstdint>

namespace Nexus::Beliefs::Tests
{
enum class ECoverageBoundaryCase : std::uint8_t
{
	Valid,
	Blocked,
	LongEdge,
	DifferentView,
	Contradictory
};
}
