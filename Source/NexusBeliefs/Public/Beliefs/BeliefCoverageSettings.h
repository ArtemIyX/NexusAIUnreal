#pragma once

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefCoverageSettings
{
	std::size_t MaxSamplesPerUpdate = 32;
	std::size_t MaxRetainedSamples = 256;
	std::size_t MaxParticleChecks = 2048;
	std::size_t MaxReinjections = 2;
	double CollapseThreshold = 0.05;
};
}
