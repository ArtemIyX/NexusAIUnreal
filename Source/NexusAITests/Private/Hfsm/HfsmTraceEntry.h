#pragma once

#include "Hfsm/HfsmRuntime.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
struct FHfsmTraceEntry
{
	char Operation;
	FHfsmStateId State;
	FHfsmBindingId Binding;
	FHfsmEventMask Events = 0;
	EHfsmExitReason ExitReason = EHfsmExitReason::Stopped;

	bool operator==(const FHfsmTraceEntry&) const = default;
};
}

#endif
