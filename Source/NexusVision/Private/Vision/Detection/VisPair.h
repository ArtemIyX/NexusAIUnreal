#pragma once

#include "Detection/PointEvidence.h"
#include "Selection/Candidate.h"
#include "Vision/Data/Enums/VisionPoint.h"
#include "Vision/Data/Enums/VisionStage.h"
#include <array>

namespace Nexus::Vision
{
struct FVisPair
{
	FCandidate Candidate{};
	FVisionObservationId ObservationId = 0;
	FVisionSequence Generation = 0;
	std::array<FPointEvidence, VisionPointCount> Points{};
	FVisionTimeUs NextDueUs = 0;
	FVisionTimeUs DeadlinePeriodUs = 0;
	FVisionTimeUs LastVisibleUs = 0;
	FVisionTimeUs LastRefreshUs = 0;
	double StageSinceUs = 0.0;
	double Accumulated = 0.0;
	EVisionStage Stage = EVisionStage::None;
	FVisionPointMask PendingPoints = 0;
	std::size_t Cursor = 0;
	FVisionTimeUs MissedPeriods = 0;
	bool bHasCompletedRefresh = false;
};
}
