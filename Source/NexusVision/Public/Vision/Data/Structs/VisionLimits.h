#pragma once

#include <cstddef>

namespace Nexus::Vision
{
struct FVisionLimits
{
	std::size_t MaxObservers = 600;
	std::size_t MaxTargets = 4096;
	std::size_t MaxPairs = 3200;
	std::size_t MaxCandidateVisits = 12'000;
	std::size_t MaxRaysPerFrame = 1500;
	std::size_t EngagedReserve = 600;
	std::size_t MaxOutstandingBatches = 4;
	std::size_t MaxBodyPoints = 8;
	std::size_t MaxReservedBytes = 32 * 1024 * 1024;
};
}
