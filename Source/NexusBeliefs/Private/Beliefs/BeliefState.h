#pragma once

#include "BeliefTrackRecord.h"
#include "Beliefs/BeliefCounters.h"
#include "Beliefs/BeliefEvidence.h"
#include "Beliefs/BeliefTrack.h"
#include "Beliefs/BeliefTransition.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Beliefs
{
struct FBeliefSettings;

struct FBeliefState
{
	RuntimeSupport::FBuffer<FBeliefTrackRecord> Slots;
	RuntimeSupport::FBuffer<FBeliefTrack> Published;
	RuntimeSupport::FBuffer<FBeliefEvidence> Seen;
	RuntimeSupport::FBuffer<FBeliefTransition> Transitions;
	FBeliefCounters Counters{};
	FBeliefGeneration LastGeneration = 0;
	FBeliefTimeUs NowUs = 0;
	bool bHasUpdated = false;

	[[nodiscard]] bool TryPrepare(const FBeliefSettings& Settings) noexcept;
	[[nodiscard]] bool Stage(const FBeliefState& Active) noexcept;
};
}
