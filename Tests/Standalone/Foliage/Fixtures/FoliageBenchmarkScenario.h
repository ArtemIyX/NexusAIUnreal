#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Foliage::Tests
{
struct FFoliageBenchmarkScenario
{
	const char* Name = "";
	std::size_t Near = 16;
	std::size_t Far = 16;
	std::size_t Instances = 0;
	std::uint32_t TileSide = 32;
	bool bIsStreaming = false;
	bool bIsSaturated = false;
	std::size_t DelayPolls = 0;
	bool bHasUniqueOrigins = false;
};
}
