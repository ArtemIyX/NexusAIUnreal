#pragma once

#include "Utility/UtilityTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Utility::Tests
{
struct FUtilityBenchmarkCase
{
	FUtilityIndex AgentCount;
	bool bUsesSampledCurves;
	bool bHasDiagnostics;
};
}

#endif
