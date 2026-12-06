#pragma once

#if defined(NEXUSHFSM_INSIGHTS) && NEXUSHFSM_INSIGHTS > 0
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSHFSM_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSHFSM_CPU_SCOPE(Name)
#endif

#if defined(NEXUSHFSM_INSIGHTS) && NEXUSHFSM_INSIGHTS > 1
#define NEXUSHFSM_CPU_DETAIL_SCOPE(Name) NEXUSHFSM_CPU_SCOPE(Name)
#else
#define NEXUSHFSM_CPU_DETAIL_SCOPE(Name)
#endif
