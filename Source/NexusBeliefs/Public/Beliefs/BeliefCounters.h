#pragma once

#include <cstddef>

namespace Nexus::Beliefs
{
struct FBeliefCounters
{
	std::size_t PreparedBytes = 0;
	std::size_t EvidenceRows = 0;
	std::size_t DuplicateRows = 0;
	std::size_t ExpiredRows = 0;
	std::size_t TrackDrops = 0;
	std::size_t TransitionDrops = 0;
	std::size_t TrackHighWater = 0;
	std::size_t DedupHighWater = 0;
	std::size_t AssociationCandidates = 0;
	std::size_t AssociatedRows = 0;
	std::size_t AmbiguousRows = 0;
	std::size_t NavQueries = 0;
	std::size_t NavFallbacks = 0;
	// Bounded seed, prediction, scoring, weighting, and resample particle visits.
	std::size_t ParticleWork = 0;
	std::size_t NormalizationVisits = 0;
	std::size_t ModeGroupingVisits = 0;
	std::size_t ParticlePoolFallbacks = 0;
	std::size_t ParticleTracks = 0;
	std::size_t ResampledTracks = 0;
	std::size_t CoverageApplied = 0;
	std::size_t CoverageDuplicates = 0;
	std::size_t CoverageChecks = 0;
	std::size_t Reinjections = 0;
	std::size_t Exhaustions = 0;
};
}
