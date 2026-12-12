#pragma once

#if defined(NEXUS_RUNTIME_SUPPORT_UNREAL) && NEXUS_RUNTIME_SUPPORT_UNREAL \
	&& defined(NEXUSSPATIAL_INSIGHTS) && NEXUSSPATIAL_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUS_SPATIAL_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_SPATIAL_SCOPE(Name)
#endif
