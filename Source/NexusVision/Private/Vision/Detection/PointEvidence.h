#pragma once

#include "Vision/Data/Structs/VisionPositionEstimate.h"
#include "Vision/VisionTypes.h"

namespace Nexus::Vision
{
struct FPointEvidence
{
	FVisionSequence LatestAccepted = 0;
	FVisionPositionEstimate Sample{};
	double Transmittance = 0.0;
};
}
