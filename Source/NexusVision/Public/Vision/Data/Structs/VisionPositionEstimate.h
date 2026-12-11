#pragma once

#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"

namespace Nexus::Vision
{
struct FVisionPositionEstimate
{
	// An accepted visible body point, not the current candidate position.
	FVisionVector PositionM{};
	FVisionSequence Sequence = 0;
	FVisionTimeUs SampleUs = 0;
	FVisionTimeUs ExpiresUs = 0;
};
}
