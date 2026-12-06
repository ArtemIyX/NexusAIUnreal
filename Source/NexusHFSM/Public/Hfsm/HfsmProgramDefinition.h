#pragma once

#include "Hfsm/HfsmGuard.h"
#include "Hfsm/HfsmState.h"
#include "Hfsm/HfsmTask.h"
#include "Hfsm/HfsmTaskBinding.h"
#include "Hfsm/HfsmTransition.h"

#include <span>

// IDs are zero-based table indices. Each binding must belong to exactly one state.
struct FHfsmProgramDefinition
{
	std::span<const FHfsmState> States;
	std::span<const FHfsmTaskBinding> Bindings;
	std::span<const FHfsmTask> Tasks;
	std::span<const FHfsmGuard> Guards;
	std::span<const FHfsmTransition> Transitions;
};
