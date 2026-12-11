#pragma once

#include "Beliefs/BeliefTypes.h"

namespace Nexus::Beliefs
{
struct FBeliefFilterSettings
{
	FBeliefTimeUs LostAfterUs = 20'000'000;
	FBeliefTimeUs StaleAfterUs = 120'000'000;
	FBeliefTimeUs RetireAfterUs = 180'000'000;
	double MaxSpeedMps = 7.0;
	double SigmaGrowthMps = 0.8;
	double LostSigmaM = 6.0;
	double ConfidenceDecaySeconds = 30.0;
	double TravelSigmas = 3.0;
	double MinimumLogLikelihood = -8.0;
	double AmbiguityMargin = 0.6;
	double IdentityBonus = 8.0;
	double DescriptorBonus = 0.8;
	double VisualContinuityBonus = 2.0;
	double RecognizedMergeDistanceM = 2.0;
};
}
