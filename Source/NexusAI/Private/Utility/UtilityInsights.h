#pragma once

#if NEXUSUTILITY_INSIGHTS && !UE_BUILD_SHIPPING
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSUTILITY_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSUTILITY_SCOPE(Name)
#endif
