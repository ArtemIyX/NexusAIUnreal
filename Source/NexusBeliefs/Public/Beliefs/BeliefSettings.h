#pragma once

#include "Beliefs/BeliefCoverageSettings.h"
#include "Beliefs/BeliefFilterSettings.h"
#include "Beliefs/BeliefParticleSettings.h"
#include "Beliefs/BeliefTypes.h"

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefSettings
{
	std::size_t MaxTracks = 16;
	std::size_t MaxEvidencePerUpdate = 32;
	std::size_t MaxRetainedEvidence = 256;
	std::size_t MaxTransitions = 64;
	std::size_t MaxPreparedBytes = 1024 * 1024;
	FBeliefTimeUs MaxLatenessUs = 3'000'000;
	FBeliefTimeUs FreshVisionUs = 250'000;
	FBeliefFilterSettings Filter{};
	FBeliefParticleSettings Particles{};
	FBeliefCoverageSettings Coverage{};
};
}
