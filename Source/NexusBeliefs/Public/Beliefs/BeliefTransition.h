#pragma once

#include "Beliefs/BeliefTrackHandle.h"
#include "Beliefs/BeliefTrackState.h"
#include "Beliefs/BeliefTransitionReason.h"

namespace Nexus::Beliefs
{
struct FBeliefTransition
{
	FBeliefTrackHandle Handle{};
	EBeliefTrackState Previous = EBeliefTrackState::None;
	EBeliefTrackState Current = EBeliefTrackState::None;
	EBeliefTransitionReason Reason = EBeliefTransitionReason::Created;
	FBeliefTimeUs AtUs = 0;
};
}
