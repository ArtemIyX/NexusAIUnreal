#pragma once

#include "Hfsm/HfsmStatus.h"
#include "Hfsm/HfsmLimits.h"

struct FHfsmResult
{
	EHfsmStatus Status = EHfsmStatus::Idle;
	FHfsmStateId ActiveLeaf = FHfsmLimits::InvalidId;
	FHfsmTransitionId Transition = FHfsmLimits::InvalidId;
	// For a completion transition, identifies the state that emitted the signal.
	FHfsmStateId CompletingState = FHfsmLimits::InvalidId;
};
