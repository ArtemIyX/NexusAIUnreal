#pragma once

#include "VisionBox.h"
#include "Vision/Data/Structs/VisionRayRequest.h"
#include "Vision/Data/Enums/VisionRayOutcome.h"

#include <span>

namespace Nexus::Vision::Tests
{
class FVisionScene
{
public:
	[[nodiscard]] static EVisionRayOutcome Trace(
		const FVisionRayRequest& Ray, std::span<const FVisionBox> Boxes) noexcept;

private:
	[[nodiscard]] static bool IntersectAxis(
		double Start, double Direction, double Min, double Max, double& Enter, double& Leave) noexcept;
	[[nodiscard]] static bool Intersects(const FVisionRayRequest& Ray, const FVisionBox& Box, double End) noexcept;
};
}
