#pragma once

#include "Vision/Data/Structs/VisionLimits.h"
#include "Vision/Data/Enums/VisionPoint.h"
#include "Vision/VisionTypes.h"
#include <array>

namespace Nexus::Vision
{
struct FVisionProfile
{
	FVisionLimits Limits{};
	std::size_t NearCandidates = 12;
	std::size_t FarCandidates = 4;
	double RangeMetres = 600.0;
	std::array<double, 3> HalfAnglesDegrees{10.0, 30.0, 100.0};
	std::array<double, 3> ZoneGain{1.0, 0.6, 0.2};
	double PeripheralMotionBoost = 4.0;
	std::array<double, VisionPointCount> PointWeights{0.30, 0.15, 0.15, 0.10, 0.10, 0.07, 0.07, 0.06};
	std::array<FVisionTimeUs, VisionPointCount> EvidenceTtlUs{
		500'000, 500'000, 500'000, 500'000, 500'000, 500'000, 500'000, 500'000};
	std::array<double, 5> Thresholds{0.0, 0.15, 0.35, 0.70, 0.90};
	std::array<double, 5> DecayPerSecond{0.4, 0.4, 0.30, 0.18, 0.12};
	double Hysteresis = 0.08;
	FVisionTimeUs MinimumHoldUs = 100'000;
	double RecognitionRangeMetres = 120.0;
	double RecognitionVisibility = 0.30;
	FVisionTimeUs EngagedRefreshUs = 40'000;
	FVisionTimeUs IdentifiedRefreshUs = 100'000;
	FVisionTimeUs NoticedRefreshUs = 150'000;
	FVisionTimeUs UnseenRefreshUs = 250'000;
	FVisionTimeUs FarRefreshUs = 666'667;
	FVisionTimeUs BatchTimeoutUs = 750'000;
	FVisionCollisionMask OcclusionMask = 1;
	double EndpointToleranceMetres = 0.001;
	// Optional delay for newly admitted ordinary pairs, bounded by their refresh interval.
	FVisionTimeUs MaxInitialRefreshDelayUs = 0;
};
}
