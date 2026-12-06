#pragma once

#include "Hfsm/HfsmTypes.h"

#include <span>

namespace Nexus::HFSM
{
struct FHfsmReadinessBatch
{
	// Parallel arrays indexed by agent. An interest of zero matches no events.
	std::span<const FHfsmEventMask> EventInterests;
	std::span<const FHfsmEventMask> Events;
	// Set bits for agents that need to step even without an event.
	FHfsmReadyMask MustStep = 0;
};
}
