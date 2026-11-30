#pragma once

#include "Utility/UtilityTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace NexusUtility::Tests
{
struct FUtilityBenchmarkCase
{
	FUtilityIndex AgentCount;
	bool bUsesSampledCurves;
	bool bHasDiagnostics;
};
}

#endif
