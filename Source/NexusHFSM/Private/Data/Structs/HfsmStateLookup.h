#pragma once

#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmStateLookup
{
	FHfsmStateId InitialLeaf = FHfsmLimits::InvalidId;
	std::size_t Depth = 0;
	std::size_t FirstTransition = 0;
	std::size_t TransitionCount = 0;
	FHfsmEventMask TransitionEvents = 0;
	bool bHasChild = false;
	bool bHasPollingTransition = false;
	bool bHasPathTransitions = false;
};
}
