#pragma once
#include "AIRuntime/RuntimeFoliageProtocol.h"

namespace Nexus::AIRuntime::RuntimeFoliageCodecDetail
{
[[nodiscard]] EFoliageSceneStatus MeasureCanonicalEnvelope(std::span<const std::byte> Bytes,
	const FRuntimeFoliageSceneLimits& Limits, FRuntimeFoliageSceneCapacity& Out) noexcept;
[[nodiscard]] bool ValidLimits(const FRuntimeFoliageSceneLimits& Limits) noexcept;
[[nodiscard]] EFoliageSceneStatus ValidateEnvelopeLimits(std::span<const std::byte> Bytes, const FRuntimeFoliageSceneLimits& Limits) noexcept;
}
