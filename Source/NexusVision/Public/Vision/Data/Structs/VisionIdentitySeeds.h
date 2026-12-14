#pragma once
#include "Vision/VisionTypes.h"
namespace Nexus::Vision
{
struct FVisionIdentitySeeds
{
	FVisionSequence NextSequence = 1;
	FVisionObservationId NextObservation = 1;
	bool operator==(const FVisionIdentitySeeds&) const = default;
};
} // namespace Nexus::Vision
