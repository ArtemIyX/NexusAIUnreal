#pragma once

#include "Vision/Data/Structs/VisionObserver.h"
#include "Vision/Data/Structs/VisionTarget.h"
#include "Vision/Data/Structs/VisionTiming.h"
#include "Vision/VisionTypes.h"
#include <span>

namespace Nexus::Vision
{
struct FVisionFrame
{
	// Supply the complete frame once, including all staggered observer slices.
	// Observer and target arrays each contain one live generation per ID, in ascending ID order.
	// Each observer's discovery lists use the host's stable traversal order. Inputs are borrowed for this call.
	// Admission uses this frame's visited candidates. Pairs absent from the selected set retire,
	// including when the visit budget defers their discovery. No evidence survives that retirement.
	FVisionFrameId Id = 0;
	FVisionTimeUs NowUs = 0;
	std::span<const FVisionObserver> Observers{};
	std::span<const FVisionTarget> Targets{};
	FVisionTiming* Timing = nullptr;
};
}
