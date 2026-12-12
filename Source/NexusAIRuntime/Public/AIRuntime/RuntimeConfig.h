#pragma once

#include "AIRuntime/RuntimeClock.h"

#include <cstdint>

namespace Nexus::AIRuntime
{
struct FRuntimeConfig
{
	std::uint64_t MaxAgents = 1024;
	std::uint64_t MaxStages = 64;
	std::uint64_t MaxReservedBytes = 64ULL * 1024 * 1024;
	std::uint32_t RateNumerator = 70;
	std::uint32_t RateDenominator = 1;
	std::uint32_t MaxCatchUpSteps = 8;

	bool operator==(const FRuntimeConfig&) const = default;
};

// Payload reservations include the state and exact slot storage; allocator metadata and the caller-owned instance are excluded.
struct FRuntimeCapacity
{
	std::uint64_t StateBytes = 0;
	std::uint64_t AgentBytes = 0;
	std::uint64_t StageBytes = 0;
	std::uint64_t ReservedBytes = 0;

	bool operator==(const FRuntimeCapacity&) const = default;
};

struct FRuntimeObservation
{
	ERuntimeLifecycle Lifecycle = ERuntimeLifecycle::Unprepared;
	FRuntimeConfig Config;
	FRuntimeCapacity Capacity;
	std::uint64_t Generation = 0;
	FRuntimeClockObservation Clock;

	bool operator==(const FRuntimeObservation&) const = default;
};
}
