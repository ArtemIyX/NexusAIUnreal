#pragma once

#include "Hfsm/HfsmRuntime.h"

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
struct FHfsmBenchmarkCase
{
	const TCHAR* Label;
	FHfsmTaskResult TickResult;
	bool bHasTransitions = false;
	FHfsmEventMask StepEvents = 0;
};
}

#endif
