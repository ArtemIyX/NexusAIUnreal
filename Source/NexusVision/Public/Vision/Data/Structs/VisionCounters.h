#pragma once

#include "Vision/VisionTypes.h"

#include <cstddef>

namespace Nexus::Vision
{
struct FVisionCounters
{
	std::size_t CandidateVisits = 0;
	std::size_t CandidateRejected = 0;
	std::size_t CandidateDeferred = 0;
	std::size_t CandidateSelected = 0;
	std::size_t ActivePairs = 0;
	std::size_t RaysScheduled = 0;
	std::size_t RaysDeferred = 0;
	std::size_t MissedDeadlines = 0;
	std::size_t MissedEngagedDeadlines = 0;
	FVisionTimeUs OldestDueAgeUs = 0;
	FVisionTimeUs OldestAppliedResultAgeUs = 0;
	std::size_t StaleResults = 0;
	std::size_t FailedResults = 0;
	std::size_t CancelledResults = 0;
	std::size_t InFlight = 0;
	std::size_t InFlightHighWater = 0;
};
}
