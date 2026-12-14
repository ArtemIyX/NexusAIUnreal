#include "Beliefs/Beliefs.h"
#include "BeliefStorage.h"
#include <algorithm>

namespace Nexus::Beliefs
{
EBeliefStatus FBeliefs::ResetForAudience(FBeliefAudienceId Audience) noexcept
{
	return Storage ? Storage->ResetForAudience(Audience) : EBeliefStatus::NotPrepared;
}
EBeliefStatus FBeliefStorage::ResetForAudience(FBeliefAudienceId InAudience) noexcept
{
	if (InAudience == 0) { return EBeliefStatus::InvalidSettings; }
	const auto Generation = GetActive().LastGeneration;
	const auto Clock = GetActive().NowUs;
	const auto Updated = GetActive().bHasUpdated;
	const auto Bytes = GetActive().Counters.PreparedBytes;
	Audience = InAudience;
	if (Updated) { SampleFloorUs = Clock; bHasSampleFloor = true; }
	for (auto& State : States)
	{
		std::fill(State.Slots.begin(), State.Slots.end(), FBeliefTrackRecord{});
		std::fill(State.Particles.begin(), State.Particles.end(), FBeliefParticle{});
		std::fill(State.BlockOwners.begin(), State.BlockOwners.end(), Settings.MaxTracks);
		std::fill(State.Modes.begin(), State.Modes.end(), FBeliefMode{});
		std::fill(State.Reappearance.begin(), State.Reappearance.end(), FBeliefReappearance{});
		State.Published.clear(); State.Seen.clear(); State.Transitions.clear(); State.SeenCoverage.clear();
		State.NavigationRevision = 0; State.OldestEvidenceUs = 0; State.Counters = {}; State.Counters.PreparedBytes = Bytes;
		State.LastGeneration = Generation; State.NowUs = Clock; State.bHasUpdated = Updated;
		State.bMeasuresTiming = false; State.bPublishesReappearance = false; State.Timing = {};
	}
	Input.clear(); CoverageInput.clear(); ParticlePriority.clear(); AssociationGrid = {};
	std::fill(ResampleScratch.begin(), ResampleScratch.end(), FBeliefParticle{});
	EvidenceIndex.Rebuild({}, 0);
	return EBeliefStatus::Ok;
}
}
