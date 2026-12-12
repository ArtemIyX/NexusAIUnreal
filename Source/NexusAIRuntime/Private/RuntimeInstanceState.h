#pragma once

#include "AIRuntime/RuntimeConfig.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
struct FInstanceAgentSlot
{
	std::uint64_t Id = 0;
	std::uint64_t Generation = 1;
};

struct FInstanceStageSlot
{
	std::uint32_t Id = 0;
	std::uint64_t Generation = 1;
};

struct FInstanceState
{
	FRuntimeConfig Config;
	FRuntimeCapacity Capacity;
	FRuntimeClock Clock;
	RuntimeSupport::FBuffer<FInstanceAgentSlot> Agents;
	RuntimeSupport::FBuffer<FInstanceStageSlot> Stages;
};
}
