#pragma once

#if defined(NEXUSSTIMULUSBUS_INSIGHTS) && NEXUSSTIMULUSBUS_INSIGHTS
#include "ProfilingDebugging/CpuProfilerTrace.h"
#define NEXUSSTIMULUSBUS_CPU_SCOPE(Name) TRACE_CPUPROFILER_EVENT_SCOPE(Name)
#else
#define NEXUSSTIMULUSBUS_CPU_SCOPE(Name)
#endif
