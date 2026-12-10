#pragma once

#include "Vision/VisionTypes.h"

#include <array>
#include <cstddef>

namespace Nexus::Vision
{
struct FRayDue
{
	static constexpr std::size_t MaxRefreshPoints = 2;
	std::size_t Slot = 0;
	std::size_t Ordinal = 0;
	FVisionTimeUs Deadline = 0;
	double Priority = 0.0;
	bool bIsEngaged = false;
	std::array<std::size_t, MaxRefreshPoints> Points{};
	std::size_t Count = 0;
	std::size_t Scheduled = 0;
};
}
