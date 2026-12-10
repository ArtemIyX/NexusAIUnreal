#pragma once

#include "Vision/VisionTypes.h"

namespace Nexus::Vision
{
struct FPointEvidence
{
	FVisionSequence LatestAccepted = 0;
	FVisionTimeUs SampleUs = 0;
	FVisionTimeUs ExpiresUs = 0;
	bool bIsClear = false;
};
}
