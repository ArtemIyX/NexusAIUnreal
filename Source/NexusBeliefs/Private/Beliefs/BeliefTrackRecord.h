#pragma once

#include "BeliefCoverageMembership.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefVisualSample.h"

#include <cstddef>
#include <optional>

namespace Nexus::Beliefs
{
struct FBeliefTrackRecord
{
	FBeliefTrack Filtered{};
	FBeliefTimeUs FilterUs = 0;
	FBeliefEvidenceKey LatestVisualKey{};
	FBeliefVisualSample LatestVisual{};
	std::optional<FBeliefTimeUs> LatestVisualUs{};
	std::optional<FBeliefTimeUs> StrongVisualUs{};
	bool bHasFreshRecognition = false;
	std::optional<std::size_t> ParticleBlock{};
	FBeliefTimeUs ParticleTimeUs = 0;
	std::uint64_t RandomState = 0;
	std::uint64_t NavMissRevision = 0;
	std::size_t ModeCount = 0;
	bool bAreParticleModesDirty = true;
	bool bIsCoverageMembershipDirty = true;
	FBeliefCoverageMembership CoverageMembership{};
	std::size_t ReappearanceCount = 0;
	std::size_t ReinjectionCount = 0;
};
}
