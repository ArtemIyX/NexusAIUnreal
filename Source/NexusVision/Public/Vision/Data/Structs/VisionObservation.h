#pragma once

#include "Vision/Data/Enums/VisionStage.h"
#include "Vision/Data/Structs/VisionPositionEstimate.h"
#include "Vision/VisionTypes.h"

#include <optional>

namespace Nexus::Vision
{
// This contract crosses the perception boundary. Audience is an opaque host route.
struct FVisionObservation
{
	FVisionObservationId Id = 0;
	FVisionAudienceId Audience = 0;
	EVisionStage Stage = EVisionStage::None;
	FVisionTimeUs LastVisibleUs = 0;
	bool bHasFreshVisibility = false;
	std::optional<FVisionPositionEstimate> PositionEstimate{};
};
}
