#pragma once

#if defined(NEXUSGOAP_INSIGHTS) && NEXUSGOAP_INSIGHTS > 0
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSGOAP_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSGOAP_CPU_SCOPE(Name)
#endif

#if defined(NEXUSGOAP_INSIGHTS) && NEXUSGOAP_INSIGHTS > 1
#define NEXUSGOAP_CPU_DETAIL_SCOPE(Name) NEXUSGOAP_CPU_SCOPE(Name)
#else
#define NEXUSGOAP_CPU_DETAIL_SCOPE(Name)
#endif
