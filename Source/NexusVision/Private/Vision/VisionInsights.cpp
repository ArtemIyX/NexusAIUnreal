#include "VisionStorage.h"

#if defined(NEXUSVISION_INSIGHTS) && NEXUSVISION_INSIGHTS
#include "ProfilingDebugging/CountersTrace.h"
#include "Traits/IsCharEncodingCompatibleWith.h"

#include <algorithm>
#include <limits>
#endif

namespace Nexus::Vision
{
void FVisionStorage::RecordInsights() const noexcept
{
#if defined(NEXUSVISION_INSIGHTS) && NEXUSVISION_INSIGHTS
	constexpr std::uint64_t MaxSigned = (std::numeric_limits<int64>::max)();
	const int64 Missed = static_cast<int64>(std::min<std::uint64_t>(Counters.MissedDeadlines, MaxSigned));
	const int64 MissedEngaged = static_cast<int64>(std::min<std::uint64_t>(Counters.MissedEngagedDeadlines, MaxSigned));
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/CandidateVisits"), static_cast<int64>(Counters.CandidateVisits));
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/RaysScheduled"), static_cast<int64>(Counters.RaysScheduled));
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/RaysDeferred"), static_cast<int64>(Counters.RaysDeferred));
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/MissedDeadlines"), Missed);
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/MissedEngagedDeadlines"), MissedEngaged);
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(TEXT("NexusVision/InFlight"), static_cast<int64>(Counters.InFlight));
	TRACE_UNCHECKED_ATOMIC_INT_VALUE(
		TEXT("NexusVision/InFlightHighWater"), static_cast<int64>(Counters.InFlightHighWater));
#endif
}
}
