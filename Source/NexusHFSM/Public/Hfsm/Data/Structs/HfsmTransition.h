#pragma once

#include "Hfsm/Data/Enums/HfsmTrigger.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmTransition
{
	FHfsmStateId Source = FHfsmLimits::InvalidId;
	FHfsmStateId Target = FHfsmLimits::InvalidId;
	EHfsmTrigger Trigger = EHfsmTrigger::PerStep;
	FHfsmEventMask EventMask = 0;
	FHfsmGuardId Guard = FHfsmLimits::InvalidId;
	FHfsmPriority Priority = 0;
};
}
