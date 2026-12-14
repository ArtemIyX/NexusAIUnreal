#pragma once

#include "AIRuntime/RuntimePerceptionReplay.h"
#include "AIRuntime/RuntimeSpatialReplay.h"
#include "AIRuntime/RuntimeUtilityReplay.h"

namespace Nexus::AIRuntime
{
struct FRuntimeReplayInitialSeeds
{
	std::uint64_t NextAgentOrdinal = 1, NextUtilityCaptureOrdinal = 1;
	std::uint64_t NextSpatialTileIncarnation = 1, NextSpatialProviderIncarnation = 1;
	std::uint64_t NextSpatialPinOrdinal = 1, NextSpatialQueryIncarnation = 1;
	FRuntimeStimulusSeeds Stimulus;
	FRuntimeHearingSeeds Hearing;
	FRuntimeVisionSeeds Vision;
	FRuntimeCognitionSeeds Cognition;
	FRuntimeBlackboardSeeds Blackboard;
	FRuntimeActionsSeeds Actions;
	FRuntimePlanningSeeds Planning;
	bool operator==(const FRuntimeReplayInitialSeeds&) const = default;
};
struct FRuntimeReplayTopology
{
	std::uint32_t UtilityRevisionCount = 0, SpatialSourceCount = 0, SpatialExposureCount = 0;
	std::uint32_t SceneCount = 0, NavigationCount = 0, ConditionBundleCount = 0, HfsmProgramCount = 0, PlanningProgramCount = 0;
	std::uint32_t SpatialDispatchCount = 0, VisionDispatchCount = 0;
	std::array<FSpatialReplayProvider, 8> SpatialProviders{};
	std::array<FVisionProviderSetup, 4> VisionProviders{};
	std::uint32_t SpatialProviderCount = 0, VisionProviderCount = 0;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeReplayTopology&) const noexcept;
};
// Complete pristine tick-zero history. Config is owned once; input byte spans belong to the separate call-scoped view.
struct FRuntimeReplaySetup
{
	FRuntimeConfig Config;
	FRuntimeReplayInitialSeeds Seeds;
	FRuntimeReplayTopology Topology;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeReplaySetup&) const noexcept;
};
struct FRuntimeReplayInputsView
{
	std::span<const FAdmissionReplayRecord> AdmissionRecords;
	std::span<const FAdmissionControlRecord> Controls;
	std::span<const FUtilityReplayRevisionView> UtilityRevisions;
	std::span<const FUtilityCatalogVisibility> UtilityVisibility;
	std::span<const FSpatialReplaySource> SpatialSources;
	std::span<const FSpatialReplayExposure> SpatialExposures;
	std::span<const FSpatialSourceVisibility> SpatialVisibility;
	std::span<const FSpatialReplayDispatch> SpatialDispatches;
	std::span<const FPerceptionReplayScene> Scenes;
	std::span<const FFoliageSceneVisibility> SceneVisibility;
	std::span<const FPerceptionReplayNavigation> Navigation;
	std::span<const FBeliefNavigationVisibility> NavigationVisibility;
	std::span<const FPerceptionReplayConditionBundle> ConditionBundles;
	std::span<const FConditionBundleVisibility> ConditionVisibility;
	std::span<const FPerceptionReplayHfsmProgram> HfsmPrograms;
	std::span<const FHfsmProgramVisibility> HfsmVisibility;
	std::span<const FPerceptionReplayPlanningProgram> PlanningPrograms;
	std::span<const FPlanningProgramVisibility> PlanningVisibility;
	std::span<const FVisionReplayDispatch> VisionDispatches;
};
}
