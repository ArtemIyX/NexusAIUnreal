#pragma once

#include "Vision/Data/Structs/VisionCandidateRef.h"
#include "Vision/Data/Enums/VisionTier.h"
#include "Vision/Data/Structs/VisionVector.h"
#include "Vision/VisionTypes.h"
#include <span>

namespace Nexus::Vision
{
struct FVisionObserver
{
	FVisionEntity Entity{};
	FVisionAudienceId Audience = 0;
	FVisionVector Eye{};
	FVisionVector Forward{1.0, 0.0, 0.0};
	EVisionTier Tier = EVisionTier::Near;
	double ViewRangeScale = 1.0;
	double AttentionGain = 1.0;
	std::span<const FVisionCandidateRef> Engaged{};
	std::span<const FVisionCandidateRef> Nearby{};
};
}
