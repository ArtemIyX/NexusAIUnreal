#pragma once

#if defined(NEXUSATTENTION_INSIGHTS) && NEXUSATTENTION_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSATTENTION_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSATTENTION_CPU_SCOPE(Name)
#endif
