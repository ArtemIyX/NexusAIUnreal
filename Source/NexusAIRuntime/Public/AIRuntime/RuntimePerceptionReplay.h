#pragma once

#include "AIRuntime/RuntimeConfig.h"

namespace Nexus::AIRuntime
{
// Captures enabled perception stages from pristine tick zero. Utility/Spatial manifest replay
// is not composable with this setup; mixed feature configurations reject replay explicitly.
struct FFoliageSceneVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FFoliageSceneVisibility&) const = default;
};
struct FPerceptionReplayScene
{
	FRuntimeFoliageKey Key;
	std::span<const std::byte> Bytes;
};
struct FPerceptionReplaySetup
{
	FRuntimeConfig Config;
	FRuntimeStimulusSeeds Stimulus;
	FRuntimeHearingSeeds Hearing;
	FRuntimeVisionSeeds Vision;
	std::array<FVisionProviderSetup, 4> VisionProviders{};
	std::uint32_t VisionProviderCount = 0, SceneManifestCount = 0, VisionDispatchCount = 0;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FPerceptionReplaySetup&) const noexcept;
};
}
