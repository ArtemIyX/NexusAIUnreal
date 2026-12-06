#pragma once

#include "Hfsm/HfsmTypes.h"

namespace Nexus::HFSM
{
struct FHfsmGuardArgs
{
	FHfsmStateId Source;
	FHfsmStateId Target;
	// When several matching states complete together, try their signals in path order.
	FHfsmStateId CompletingState;
	FHfsmEventMask Events;
};
}
