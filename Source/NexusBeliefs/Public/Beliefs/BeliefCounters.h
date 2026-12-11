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
};
}
