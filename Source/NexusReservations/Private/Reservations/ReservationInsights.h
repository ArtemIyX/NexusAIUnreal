#pragma once

#if defined(NEXUSRESERVATIONS_INSIGHTS) && NEXUSRESERVATIONS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSRESERVATIONS_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSRESERVATIONS_SCOPE(Name)
#endif
