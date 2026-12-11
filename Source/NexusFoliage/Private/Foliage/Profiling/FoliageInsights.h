#pragma once

#if defined(NEXUSFOLIAGE_INSIGHTS) && NEXUSFOLIAGE_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Traits/IsCharEncodingCompatibleWith.h"
#define NEXUS_FOLIAGE_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#define NEXUS_FOLIAGE_SCOPE_IF(Name, Condition) TRACE_CPUPROFILER_EVENT_SCOPE_CONDITIONAL(Name, Condition)
#else
#define NEXUS_FOLIAGE_SCOPE(Name)
#define NEXUS_FOLIAGE_SCOPE_IF(Name, Condition)
#endif

#if defined(NEXUSFOLIAGE_DETAILED_INSIGHTS) && NEXUSFOLIAGE_DETAILED_INSIGHTS
#define NEXUS_FOLIAGE_DETAIL(Name) NEXUS_FOLIAGE_SCOPE(Name)
#define NEXUS_FOLIAGE_DETAIL_IF(Name, Condition) NEXUS_FOLIAGE_SCOPE_IF(Name, Condition)
#else
#define NEXUS_FOLIAGE_DETAIL(Name)
#define NEXUS_FOLIAGE_DETAIL_IF(Name, Condition)
#endif
