#pragma once

#include "Hfsm/HfsmTypes.h"

struct FHfsmTaskArgs
{
	FHfsmStateId State;
	FHfsmBindingId Binding;
	FHfsmEventMask Events;
};
