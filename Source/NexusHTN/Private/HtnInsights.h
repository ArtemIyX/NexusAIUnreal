#pragma once

#if defined(NEXUSHTN_INSIGHTS) && NEXUSHTN_INSIGHTS > 0
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSHTN_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSHTN_CPU_SCOPE(Name)
#endif

#if defined(NEXUSHTN_INSIGHTS) && NEXUSHTN_INSIGHTS > 1
#define NEXUSHTN_CPU_DETAIL_SCOPE(Name) NEXUSHTN_CPU_SCOPE(Name)
#else
#define NEXUSHTN_CPU_DETAIL_SCOPE(Name)
#endif
