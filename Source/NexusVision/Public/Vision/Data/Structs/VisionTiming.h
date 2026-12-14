#pragma once

#include <cstdint>

namespace Nexus::Vision
{
struct FVisionTiming
{
	std::uint64_t GatherNs = 0;
	std::uint64_t SelectionNs = 0;
	std::uint64_t SchedulingNs = 0;
	std::uint64_t SubmissionNs = 0;
	std::uint64_t ResultsNs = 0;
	std::uint64_t DetectionNs = 0;
	std::uint64_t AdapterNs = 0;
};
}
