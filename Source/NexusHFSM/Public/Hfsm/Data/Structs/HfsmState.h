#pragma once

#include "Hfsm/Data/Enums/HfsmCompletionPolicy.h"
#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmState
{
	FHfsmStateId Parent = FHfsmLimits::InvalidId;
	FHfsmStateId InitialChild = FHfsmLimits::InvalidId;
	FHfsmBindingId FirstBinding = 0;
	FHfsmId BindingCount = 0;
	EHfsmCompletionPolicy Completion = EHfsmCompletionPolicy::All;
};
}
