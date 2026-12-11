#pragma once

#if defined(NEXUSFOLIAGE_INSIGHTS) && NEXUSFOLIAGE_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Traits/IsCharEncodingCompatibleWith.h"
#define NEXUS_FOLIAGE_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUS_FOLIAGE_SCOPE(Name)
#endif
