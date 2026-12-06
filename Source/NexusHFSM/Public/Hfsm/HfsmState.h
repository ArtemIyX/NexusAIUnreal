#pragma once

#include "Hfsm/HfsmCompletionPolicy.h"
#include "Hfsm/HfsmLimits.h"

struct FHfsmState
{
	FHfsmStateId Parent = FHfsmLimits::InvalidId;
	FHfsmStateId InitialChild = FHfsmLimits::InvalidId;
	FHfsmBindingId FirstBinding = 0;
	FHfsmId BindingCount = 0;
	EHfsmCompletionPolicy Completion = EHfsmCompletionPolicy::All;
};
