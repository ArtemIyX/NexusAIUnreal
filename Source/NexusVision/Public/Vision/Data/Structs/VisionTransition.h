#pragma once

#include "Vision/Data/Structs/VisionObservation.h"

namespace Nexus::Vision
{
// Changes are queued by phase and pair key. Each pair's stage progression is ordered.
struct FVisionTransition
{
	FVisionObservation Observation{};
	EVisionStage Previous = EVisionStage::None;
	FVisionTimeUs ChangedUs = 0;
};
}
