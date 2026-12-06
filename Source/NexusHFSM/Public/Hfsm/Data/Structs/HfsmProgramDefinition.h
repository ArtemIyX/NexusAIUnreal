#pragma once

#include "Hfsm/HfsmGuard.h"
#include "Hfsm/Data/Structs/HfsmState.h"
#include "Hfsm/Data/Structs/HfsmTask.h"
#include "Hfsm/Data/Structs/HfsmTaskBinding.h"
#include "Hfsm/Data/Structs/HfsmTransition.h"

#include <span>

namespace Nexus::HFSM
{
// IDs are zero-based table indices. Each binding must belong to exactly one state.
struct FHfsmProgramDefinition
{
	std::span<const FHfsmState> States;
	std::span<const FHfsmTaskBinding> Bindings;
	std::span<const FHfsmTask> Tasks;
	std::span<const FHfsmGuard> Guards;
	std::span<const FHfsmTransition> Transitions;
};
}
