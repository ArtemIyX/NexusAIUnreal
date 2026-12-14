#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
enum class ESpatialQueryPose : std::uint8_t
{
	Crouch,
	PeekLeft,
	PeekRight,
	PeekOver,
	Upright,
};
}
