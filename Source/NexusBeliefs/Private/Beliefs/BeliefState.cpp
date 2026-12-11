#include "BeliefState.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefSettings.h"

#include <algorithm>

namespace Nexus::Beliefs
{
bool FBeliefState::TryPrepare(const FBeliefSettings& Settings) noexcept
{
	const FBeliefParticleSettings& Limits = Settings.Particles;
	if (!Slots.TryResize(Settings.MaxTracks) || !Published.TryReserve(Settings.MaxTracks)
		|| !Seen.TryReserve(Settings.MaxRetainedEvidence) || !Transitions.TryReserve(Settings.MaxTransitions)
		|| !Particles.TryResize(Limits.MaxParticles) || !BlockOwners.TryResize(Limits.MaxParticles / Limits.PerTrack)
		|| !Modes.TryResize(Settings.MaxTracks * MaxModes) || !Reappearance.TryResize(Settings.MaxTracks * MaxModes)
		|| !SeenCoverage.TryReserve(Settings.Coverage.MaxRetainedSamples))
	{
		return false;
	}
	for (std::size_t& Owner : BlockOwners)
	{
		Owner = Settings.MaxTracks;
	}
	return true;
}

bool FBeliefState::Stage(const FBeliefState& Active) noexcept
{
	NEXUS_BELIEFS_SCOPE(NexusBeliefs_StageCandidate);
	if (Active.Slots.size() > Slots.capacity() || Active.Seen.size() > Seen.capacity() || !Slots.TryCopy(Active.Slots)
		|| !Seen.TryCopy(Active.Seen) || Active.Particles.size() > Particles.capacity()
		|| Active.BlockOwners.size() > BlockOwners.capacity() || Active.SeenCoverage.size() > SeenCoverage.capacity()
		|| (!Active.SeenCoverage.empty() && !SeenCoverage.TryCopy(Active.SeenCoverage))
		|| (!Active.BlockOwners.empty() && !BlockOwners.TryCopy(Active.BlockOwners)))
	{
		return false;
	}
	if (Active.SeenCoverage.empty())
	{
		SeenCoverage.clear();
	}
	if (!BlockOwners.empty())
	{
		const std::size_t BlockSize = Active.Particles.size() / BlockOwners.size();
		for (std::size_t Block = 0; Block < BlockOwners.size(); ++Block)
		{
			if (BlockOwners[Block] != Slots.size())
			{
				const std::size_t Offset = Block * BlockSize;
				std::copy_n(Active.Particles.data() + Offset, BlockSize, Particles.data() + Offset);
			}
		}
	}
	for (FBeliefTrackRecord& Record : Slots)
	{
		Record.bHasFreshRecognition = false;
	}
	Published.clear();
	Transitions.clear();
	Counters = {};
	Counters.PreparedBytes = Active.Counters.PreparedBytes;
	Counters.TrackHighWater = Active.Counters.TrackHighWater;
	Counters.DedupHighWater = Active.Counters.DedupHighWater;
	LastGeneration = Active.LastGeneration;
	OldestEvidenceUs = Active.OldestEvidenceUs;
	NavigationRevision = Active.NavigationRevision;
	return true;
}
}
