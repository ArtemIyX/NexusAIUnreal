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
struct FBeliefNavigationVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FBeliefNavigationVisibility&) const = default;
};
struct FPerceptionReplayNavigation
{
	Beliefs::FBeliefNavigationKey Key;
	std::span<const std::byte> Bytes;
};
struct FConditionBundleVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FConditionBundleVisibility&) const = default;
};
struct FPerceptionReplayConditionBundle
{
	ConditionVM::FConditionBundleKey Key;
	std::span<const std::byte> Bytes;
};
struct FHfsmProgramVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FHfsmProgramVisibility&) const = default;
};
struct FPerceptionReplayHfsmProgram
{
	FRuntimeHfsmProgramKey Key;
	std::span<const std::byte> Bytes;
};
struct FPlanningProgramVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FPlanningProgramVisibility&) const = default;
};
struct FPerceptionReplayPlanningProgram
{
	FRuntimePlanningProgramKey Key;
	std::span<const std::byte> Bytes;
};
struct FPerceptionReplaySetup
{
	FRuntimeConfig Config;
	FRuntimeStimulusSeeds Stimulus;
	FRuntimeHearingSeeds Hearing;
	FRuntimeVisionSeeds Vision;
	FRuntimeCognitionSeeds Cognition;
	FRuntimeBlackboardSeeds Blackboard;
	FRuntimeActionsSeeds Actions;
	FRuntimePlanningSeeds Planning;
	std::uint64_t InitialNextAgentOrdinal = 1;
	std::uint32_t ConditionBundleManifestCount = 0, HfsmProgramManifestCount = 0, PlanningProgramManifestCount = 0;
	std::uint32_t NavigationManifestCount = 0;
	std::array<FVisionProviderSetup, 4> VisionProviders{};
	std::uint32_t VisionProviderCount = 0, SceneManifestCount = 0, VisionDispatchCount = 0;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FPerceptionReplaySetup&) const noexcept;
};
}
