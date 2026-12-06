#pragma once

#include "Hfsm/HfsmTypes.h"

namespace NexusHFSM
{
struct FHfsmTaskArgs
{
	FHfsmStateId State;
	FHfsmBindingId Binding;
	FHfsmEventMask Events;
};
}
