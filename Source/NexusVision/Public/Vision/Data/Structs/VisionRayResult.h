#pragma once

#include "Vision/Data/Enums/VisionRayOutcome.h"
#include "Vision/VisionTypes.h"

namespace Nexus::Vision
{
struct FVisionRayResult
{
	FVisionSequence Sequence = 0;
	EVisionRayOutcome Outcome = EVisionRayOutcome::Failed;
	double MediaTransmittance = 1.0;
};
}
