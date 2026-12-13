#pragma once

#include "Hfsm/Data/Structs/HfsmLimits.h"

namespace Nexus::HFSM
{
struct FHfsmGuardArgs
{
	FHfsmStateId Source;
	FHfsmStateId Target;
	// When several matching states complete together, try their signals in path order.
	FHfsmStateId CompletingState;
	FHfsmEventMask Events;
	FHfsmGuardId Guard = FHfsmLimits::InvalidId;
};
}
