#include "BeliefState.h"

#include "Beliefs/BeliefSettings.h"

namespace Nexus::Beliefs
{
bool FBeliefState::TryPrepare(const FBeliefSettings& Settings) noexcept
{
	return Slots.TryResize(Settings.MaxTracks) && Published.TryReserve(Settings.MaxTracks)
		&& Seen.TryReserve(Settings.MaxRetainedEvidence) && Transitions.TryReserve(Settings.MaxTransitions);
}

bool FBeliefState::Stage(const FBeliefState& Active) noexcept
{
	if (Active.Slots.size() > Slots.capacity() || Active.Seen.size() > Seen.capacity() || !Slots.TryCopy(Active.Slots)
		|| !Seen.TryCopy(Active.Seen))
	{
		return false;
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
	return true;
}
}
