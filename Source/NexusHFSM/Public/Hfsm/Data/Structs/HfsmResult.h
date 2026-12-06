#pragma once

#include "Hfsm/Data/Enums/HfsmStatus.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmResult
{
	EHfsmStatus Status = EHfsmStatus::Idle;
	FHfsmStateId ActiveLeaf = FHfsmLimits::InvalidId;
	FHfsmTransitionId Transition = FHfsmLimits::InvalidId;
	// For a completion transition, identifies the state that emitted the signal.
	FHfsmStateId CompletingState = FHfsmLimits::InvalidId;
};
}
