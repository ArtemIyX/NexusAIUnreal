#pragma once

#include "Hfsm/Data/Enums/HfsmExitReason.h"
#include "Hfsm/Data/Structs/HfsmTaskArgs.h"
#include "Hfsm/Data/Structs/HfsmTaskResult.h"

namespace Nexus::HFSM
{
// A callback may use its context for the duration of the call. It must not
// re-enter the same instance or retain the temporary argument view.
struct FHfsmTask
{
	void (*Enter)(void*, const FHfsmTaskArgs&) noexcept = nullptr;
	FHfsmTaskResult (*Tick)(void*, const FHfsmTaskArgs&) noexcept = nullptr;
	void (*Exit)(void*, const FHfsmTaskArgs&, EHfsmExitReason) noexcept = nullptr;
};
}
