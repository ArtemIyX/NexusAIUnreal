#pragma once

#include "Selection/PairKey.h"
#include "Vision/Data/Structs/VisionObserver.h"

namespace Nexus::Vision
{
struct FCandidate
{
	FPairKey Key{};
	std::size_t ObserverIndex = 0;
	std::size_t TargetIndex = 0;
	std::size_t Slot = 0;
	double Threat = 0.0;
	double AngularSize = 0.0;
	double Motion = 0.0;
	double Gain = 0.0;
	double DistanceSquared = 0.0;
	FVisionPointMask Available = 0;
	EVisionTier Tier = EVisionTier::Near;
	std::uint8_t Zone = 0;
	bool bIsEngaged = false;
	bool bHasRecognitionCue = false;
};
}
