#pragma once

#include "Hfsm/HfsmTypes.h"

namespace Nexus::HFSM
{
struct FHfsmTaskArgs
{
	FHfsmStateId State;
	FHfsmBindingId Binding;
	FHfsmEventMask Events;
};
}
