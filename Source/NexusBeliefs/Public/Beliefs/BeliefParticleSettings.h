#pragma once

#include "Beliefs/BeliefTypes.h"

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefParticleSettings
{
	std::size_t MaxParticles = 256;
	std::size_t PerTrack = 16;
	std::size_t MaxNavQueries = 768;
	std::size_t MaxParticleWork = 2048;
	std::size_t MaxCatchupSteps = 3;
	FBeliefTimeUs IntervalUs = 333'333;
	double ProjectionRadiusM = 2.0;
	double StayProbability = 0.25;
	double ResampleFraction = 0.5;
	std::uint64_t Seed = 1;
};
}
