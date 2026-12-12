#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialQueryStage : std::uint8_t
{
	Idle,
	Generate,
	Navigation,
	Rays,
	Drain,
};
}
