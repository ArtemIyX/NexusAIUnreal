#pragma once

#if defined(NEXUSBELIEFS_INSIGHTS) && NEXUSBELIEFS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUS_BELIEFS_ADAPTER_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_BELIEFS_ADAPTER_SCOPE(Name)
#endif
