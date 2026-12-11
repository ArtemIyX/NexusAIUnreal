#pragma once

#include <cstdint>

namespace Nexus::Beliefs::Tests
{
enum class EBeliefBenchmarkWorkload : std::uint8_t
{
	Steady,
	Delayed,
	Dense,
	Saturated,
	MissingTiles,
	Mixed
};
}
