#pragma once

#include "Vision/Data/Structs/VisionEntity.h"
#include "Vision/Data/Enums/VisionPoint.h"
#include "Vision/Data/Enums/VisionTier.h"
#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"
#include <cstddef>

namespace Nexus::Vision
{
struct FVisionRayRequest
{
	FVisionEntity Observer{};
	FVisionEntity Target{};
	FVisionVector From{};
	FVisionVector To{};
	EVisionPoint Point = EVisionPoint::Chest;
	FVisionCollisionMask OcclusionMask = 1;
	double EndpointToleranceMetres = 0.001;
	FVisionTimeUs SampleUs = 0;
	FVisionFrameId SubmitFrame = 0;
	FVisionSequence Sequence = 0;
	FVisionSequence PairGeneration = 0;
	std::size_t PairSlot = 0;
	EVisionTier Tier = EVisionTier::Near;
};
}
