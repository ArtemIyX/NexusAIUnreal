#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeTypes.h"

#include <cstdint>

namespace Nexus::AIRuntime
{
// Simulation time uses the configured rational tick rate; failure preserves Out.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus SimulationTickToMicroseconds(std::uint64_t Tick,
	std::uint32_t Numerator, std::uint32_t Denominator, std::uint64_t& Out) noexcept;
}
