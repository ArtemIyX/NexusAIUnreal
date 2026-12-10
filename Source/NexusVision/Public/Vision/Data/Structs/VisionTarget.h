#pragma once

#include "Vision/Data/Structs/VisionEntity.h"
#include "Vision/Data/Enums/VisionPoint.h"
#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"
#include <array>

namespace Nexus::Vision
{
struct FVisionTarget
{
	FVisionEntity Entity{};
	// Chest remains usable as the fallback when the animated pose is unavailable.
	std::array<FVisionVector, VisionPointCount> Points{};
	FVisionPointMask PointMask = 1;
	double Threat = 1.0;
	double AngularSize = 1.0;
	double Motion = 0.0;
	double Contrast = 1.0;
	bool bHasRecognitionCue = false;
};
}
