#include "BeliefState.h"

#include "BeliefTrace.h"

#include "Beliefs/BeliefSettings.h"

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
		|| (!Active.Particles.empty()
			&& (!Particles.TryCopy(Active.Particles) || !BlockOwners.TryCopy(Active.BlockOwners))))
	{
		return false;
	}
	if (Active.SeenCoverage.empty())
	{
		SeenCoverage.clear();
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
	NavigationRevision = Active.NavigationRevision;
	return true;
}
}
