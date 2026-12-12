#pragma once

#if defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUS_SPATIAL_HOST_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_SPATIAL_HOST_SCOPE(Name)
#endif
