#pragma once

#include "Vision/VisionTypes.h"

namespace Nexus::Vision
{
struct FVisionTransmittanceAdmission
{
	FVisionFrameId Frame = 0;
	FVisionTimeUs SampleUs = 0;
	std::uint64_t SceneRevision = 0;
};
}
