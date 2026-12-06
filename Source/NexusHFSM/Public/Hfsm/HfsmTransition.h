#pragma once

#include "Hfsm/HfsmTrigger.h"
#include "Hfsm/HfsmLimits.h"

struct FHfsmTransition
{
	FHfsmStateId Source = FHfsmLimits::InvalidId;
	FHfsmStateId Target = FHfsmLimits::InvalidId;
	EHfsmTrigger Trigger = EHfsmTrigger::PerStep;
	FHfsmEventMask EventMask = 0;
	FHfsmGuardId Guard = FHfsmLimits::InvalidId;
	FHfsmPriority Priority = 0;
};
