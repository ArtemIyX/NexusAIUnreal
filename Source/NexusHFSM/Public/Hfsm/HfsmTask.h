#pragma once

#include "Hfsm/HfsmExitReason.h"
#include "Hfsm/HfsmTaskArgs.h"
#include "Hfsm/HfsmTaskResult.h"

// A callback may use its context for the duration of the call. It must not
// re-enter the same instance or retain the temporary argument view.
struct FHfsmTask
{
	void (*Enter)(void*, const FHfsmTaskArgs&) noexcept = nullptr;
	FHfsmTaskResult (*Tick)(void*, const FHfsmTaskArgs&) noexcept = nullptr;
	void (*Exit)(void*, const FHfsmTaskArgs&, EHfsmExitReason) noexcept = nullptr;
};
