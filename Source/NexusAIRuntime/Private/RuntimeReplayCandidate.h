#pragma once
#include "AIRuntime/RuntimeReplay.h"
#include "RuntimeInstanceState.h"
namespace Nexus::AIRuntime
{
struct FRuntimeReplayCandidate
{
	FRuntimeReplaySetup Setup;
	FRuntimeCapacity Capacity;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> Foliage;
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> Navigation;
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> Conditions;
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> HfsmPrograms;
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> PlanningPrograms;
	RuntimeSupport::TUnique<FRuntimeUtilityState> Utility;
	RuntimeSupport::TUnique<FRuntimeSpatialState> Spatial;
	RuntimeSupport::TUnique<FRuntimeStimulusState> Stimulus;
	RuntimeSupport::TUnique<FRuntimeHearingState> Hearing;
	RuntimeSupport::TUnique<FRuntimeVisionState> Vision;
	RuntimeSupport::TUnique<FRuntimeCognitionState> Cognition;
	RuntimeSupport::TUnique<FRuntimeBlackboardState> Blackboard;
	RuntimeSupport::TUnique<FRuntimeActionsState> Actions;
	RuntimeSupport::TUnique<FRuntimePlanningState> Planning;
	RuntimeSupport::FBuffer<FFoliageSceneVisibility> SceneVisibility;
	RuntimeSupport::FBuffer<FBeliefNavigationVisibility> NavigationVisibility;
	RuntimeSupport::FBuffer<FConditionBundleVisibility> ConditionVisibility;
	RuntimeSupport::FBuffer<FHfsmProgramVisibility> HfsmVisibility;
	RuntimeSupport::FBuffer<FPlanningProgramVisibility> PlanningVisibility;
	std::uint64_t VisionLaneBytes = 0;
};
[[nodiscard]] ERuntimeStatus ValidateRuntimeReplay(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&) noexcept;
[[nodiscard]] ERuntimeStatus PrepareRuntimeReplayCandidate(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&, FRuntimeReplayCandidate&) noexcept;
void CommitRuntimeReplayCandidate(FInstanceState&, FRuntimeReplayCandidate&&) noexcept;
namespace RuntimeReplaySpatial
{
[[nodiscard]] ERuntimeStatus Validate(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&, std::uint64_t StopTick) noexcept;
[[nodiscard]] ERuntimeStatus Prepare(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&, FRuntimeReplayCandidate&) noexcept;
}
namespace RuntimeReplayPerception
{
[[nodiscard]] ERuntimeStatus Validate(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&, std::uint64_t StopTick, std::uint64_t& OutVisionLaneBytes) noexcept;
[[nodiscard]] ERuntimeStatus Prepare(const FInstanceState&, const FRuntimeReplaySetup&, const FRuntimeReplayInputsView&, FRuntimeReplayCandidate&) noexcept;
}
}
