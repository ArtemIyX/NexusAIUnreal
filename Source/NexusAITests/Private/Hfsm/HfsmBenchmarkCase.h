#pragma once

#include "Hfsm/HfsmRuntime.h"

#include "CoreTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexusHFSM::Tests
{
struct FHfsmBenchmarkCase
{
	const TCHAR* Label;
	FHfsmTaskResult TickResult;
	bool bHasTransitions = false;
};
}

#endif
