#pragma once

#include <cstddef>

namespace Nexus::Vision
{
enum class EVisionPoint : std::size_t
{
	Chest,
	Head,
	Pelvis,
	LeftShoulder,
	RightShoulder,
	LeftKnee,
	RightKnee,
	Hands,
	Count
};
inline constexpr std::size_t VisionPointCount = static_cast<std::size_t>(EVisionPoint::Count);
}
