#pragma once

#include "AIRuntime/RuntimeConfig.h"
#include "AIRuntime/RuntimeStage.h"
#include "RuntimeAdmissionState.h"
#include "RuntimeUtilityState.h"
#include "RuntimeSpatialState.h"
#include "RuntimeStimulusState.h"
#include "RuntimeHearingState.h"
#include "RuntimeFoliageCatalogState.h"
#include "RuntimeVisionState.h"
#include "RuntimeCognitionState.h"
#include "RuntimeBeliefNavigationCatalogState.h"
#include "RuntimeConditionBundleCatalogState.h"
#include "RuntimeBlackboardState.h"
#include "RuntimeBlackboardProjectionState.h"
#include "RuntimeActionsState.h"
#include "RuntimeHfsmProgramCatalogState.h"
#include "RuntimePlanningState.h"
#include "RuntimePlanningProgramCatalogState.h"
#include "AIRuntime/RuntimePerceptionReplay.h"
#include "AIRuntime/RuntimeReplay.h"
#include "RuntimePerceptionStages.h"
#include "AITransport/EndpointRegistry.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "Scheduler/Scheduler.h"
#include "Scheduler/Data/Structs/FSchedulerConfigView.h"
#include "Scheduler/Data/Structs/FSchedulerTickInput.h"
#include "Scheduler/Data/Structs/FSchedulerTickOutput.h"

#include <array>
#include <optional>

namespace Nexus::AIRuntime
{
inline std::uint32_t EnabledBuiltinStageCount(const FRuntimeConfig& Config) noexcept
{
	return (Config.Utility.bEnabled ? 1u : 0u) + (Config.Spatial.bEnabled ? 1u : 0u)
		+ (Config.Stimulus.bEnabled ? 1u : 0u) + (Config.Hearing.bEnabled ? 1u : 0u) + (Config.Vision.bEnabled ? 1u : 0u)
		+ (Config.Attention.bEnabled ? 1u : 0u) + (Config.Beliefs.bEnabled ? 1u : 0u) + (Config.Blackboard.bEnabled ? 1u : 0u)
		+ (Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled ? 1u : 0u)
		+ (Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled ? 1u : 0u);
}
inline bool IsEnabledBuiltinStage(const FRuntimeConfig& Config, std::uint64_t Id) noexcept
{
	return (Config.Utility.bEnabled && Id == UtilityStageId) || (Config.Spatial.bEnabled && Id == SpatialStageId)
		|| (Config.Stimulus.bEnabled && Id == StimulusStageId) || (Config.Hearing.bEnabled && Id == HearingStageId)
		|| (Config.Vision.bEnabled && Id == VisionStageId) || (Config.Attention.bEnabled && Id == AttentionStageId)
		|| (Config.Beliefs.bEnabled && Id == BeliefsStageId) || (Config.Blackboard.bEnabled && Id == BlackboardStageId)
		|| ((Config.Actions.bHfsmEnabled || Config.Actions.bReservationsEnabled) && Id == ActionsStageId)
		|| ((Config.Planning.bGoapEnabled || Config.Planning.bHtnEnabled) && Id == PlanningStageId);
}
struct FInstanceAgentSlot
{
	FAgentLogicalKey Key;
	std::uint64_t Generation = 1;
	bool bOccupied = false;
	bool bRetired = false;
	bool bUtility = false;
	bool bConnectionOwned = false;
};

struct FInstanceStageSlot
{
	FStageDefinition Definition;
	RuntimeSupport::TShared<IRuntimeStage> Stage;
	FStageObservation Observation;
	std::array<FStagePublication, 2> Publications;
	std::optional<std::uint64_t> FirstEligible;
	std::uint8_t Active = 0;
	std::uint8_t Entry = 0;
	std::size_t PendingBytes = 0;
	ERuntimeStatus PublishStatus = ERuntimeStatus::Ready;
	bool bPublished = false;
	bool bOwnsClaim = false;
};

struct FInstanceState
{
	static constexpr std::size_t MaxStages = 256;
	~FInstanceState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
		std::span<const FStageRegistration> Registrations, std::span<const FStageEdge> Edges) noexcept;
	[[nodiscard]] ERuntimeStatus PrepareStages(std::span<const FStageRegistration> Registrations,
		std::span<const FStageEdge> Dependencies) noexcept;
	[[nodiscard]] ERuntimeStatus ClaimStages(std::uint64_t Identity, FInstanceState* Previous) noexcept;
	void TransferClaims(FInstanceState* Previous) noexcept;
	void ArmStop() noexcept;
	[[nodiscard]] ERuntimeStatus StopInstance(std::uint64_t Tick, bool bRecordControl = true) noexcept;
	void RunTicks(FRuntimeAdvanceResult& Result) noexcept;
	void CaptureFoliageVisibility(std::uint64_t Tick) noexcept;
	void CaptureBeliefNavigationVisibility(std::uint64_t Tick) noexcept;
	void CaptureConditionBundleVisibility(std::uint64_t Tick) noexcept;
	void CaptureHfsmProgramVisibility(std::uint64_t Tick) noexcept;
	void CapturePlanningProgramVisibility(std::uint64_t Tick) noexcept;
	[[nodiscard]] std::size_t FindStage(std::uint64_t Id) const noexcept;
	[[nodiscard]] std::span<std::byte> PublicationBuffer(std::size_t Index, std::uint8_t Buffer) noexcept;
	[[nodiscard]] std::span<const std::byte> PublicationBuffer(std::size_t Index, std::uint8_t Buffer) const noexcept;

	[[nodiscard]] ERuntimeStatus FindAgent(FAgentHandle Handle, std::size_t& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus FindAgentSlot(FAgentRegistration Registration, std::size_t& Out) const noexcept;
	void CommitAgent(std::size_t Index, FAgentRegistration Registration, bool bUtility, FAgentRegistrationResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus FindAgentLogicalKey(FAgentLogicalKey Key, std::size_t& Out) const noexcept;
	void RemoveAgentAt(std::size_t Index, std::uint64_t Tick) noexcept;
	void RemoveConnectionAgents(FAgentSourceKey Source, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus FindUtility(FAgentHandle Handle, std::size_t& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveAgent(FAgentHandle Handle, std::uint64_t Tick) noexcept;

	FRuntimeConfig Config;
	FRuntimeCapacity Capacity;
	FRuntimeClock Clock;
	FRuntimeAdmissionState Admission;
	RuntimeSupport::TUnique<AITransport::FEndpointRegistry> OwnedRegistry;
	FRuntimeStopDiagnostics StopDiagnostics;
	ERuntimeStatus StopStatus = ERuntimeStatus::Ready;
	bool bStopArmed = false;
	bool bOwnedRegistryStopped = false;
	RuntimeSupport::FBuffer<FInstanceAgentSlot> Agents;
	RuntimeSupport::FBuffer<FInstanceStageSlot> Stages;
	RuntimeSupport::FBuffer<FStageEdge> Edges;
	RuntimeSupport::FBuffer<std::byte> Publications;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerRequest> Requests;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerDecision> Decisions;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerSliceSummary> Summaries;
	RuntimeSupport::FBuffer<Scheduler::FSchedulerSliceBudget> Budgets;
	Scheduler::FScheduler Planner;
	std::array<std::size_t, MaxStages> Order{};
	std::size_t StageCount = 0;
	std::uint64_t OwnerIdentity = 0;
	std::uint64_t DirectoryEpoch = 0;
	std::uint64_t NextAgentOrdinal = 1;
	RuntimeSupport::TUnique<FRuntimeUtilityState> Utility;
	RuntimeSupport::TUnique<FRuntimeSpatialState> Spatial;
	RuntimeSupport::TUnique<FRuntimeStimulusState> Stimulus;
	RuntimeSupport::TUnique<FRuntimeHearingState> Hearing;
	RuntimeSupport::TShared<FRuntimeFoliageCatalogState> Foliage;
	RuntimeSupport::TUnique<FRuntimeVisionState> Vision;
	RuntimeSupport::TShared<FRuntimeBeliefNavigationCatalogState> BeliefNavigation;
	RuntimeSupport::TUnique<FRuntimeCognitionState> Cognition;
	RuntimeSupport::TShared<FRuntimeConditionBundleCatalogState> ConditionBundles;
	RuntimeSupport::TUnique<FRuntimeBlackboardState> Blackboard;
	FRuntimeBlackboardProjectionState BlackboardProjection;
	RuntimeSupport::TShared<FRuntimeHfsmProgramCatalogState> HfsmPrograms;
	RuntimeSupport::TUnique<FRuntimeActionsState> Actions;
	RuntimeSupport::TShared<FRuntimePlanningProgramCatalogState> PlanningPrograms;
	RuntimeSupport::TUnique<FRuntimePlanningState> Planning;
	RuntimeSupport::FBuffer<FPlanningProgramVisibility> PlanningProgramVisibility;
	std::uint32_t PlanningProgramVisiblePrefix = 0, PlanningProgramVisibilityCursor = 0;
	bool bPlanningProgramVisibilityFailure = false;
	RuntimeSupport::FBuffer<FHfsmProgramVisibility> HfsmProgramVisibility;
	std::uint32_t HfsmProgramVisiblePrefix = 0, HfsmProgramVisibilityCursor = 0;
	bool bHfsmProgramVisibilityFailure = false;
	RuntimeSupport::FBuffer<FConditionBundleVisibility> ConditionBundleVisibility;
	std::uint32_t ConditionBundleVisiblePrefix = 0, ConditionBundleVisibilityCursor = 0;
	bool bConditionBundleVisibilityFailure = false;
	RuntimeSupport::FBuffer<FBeliefNavigationVisibility> NavigationVisibility;
	std::uint32_t NavigationVisiblePrefix = 0, NavigationVisibilityCursor = 0;
	bool bNavigationVisibilityFailure = false;
	RuntimeSupport::FBuffer<FFoliageSceneVisibility> FoliageVisibility;
	std::uint32_t FoliageVisiblePrefix = 0;
	std::uint32_t FoliageVisibilityCursor = 0;
	bool bFoliageVisibilityFailure = false;
	std::uint64_t NextSpatialTileIncarnation = 1;
	std::uint64_t NextSpatialProviderIncarnation = 1;
	std::uint64_t NextSpatialPinOrdinal = 1;
	std::uint64_t NextSpatialQueryIncarnation = 1;
	FRuntimeStimulusSeeds StimulusSeeds;
	FRuntimeHearingSeeds HearingSeeds;
	FRuntimeVisionSeeds VisionSeeds;
	FRuntimeCognitionSeeds CognitionSeeds;
	FRuntimeBlackboardSeeds BlackboardSeeds;
	FRuntimeActionsSeeds ActionsSeeds;
	FRuntimePlanningSeeds PlanningSeeds;
	std::uint64_t PerceptionInitialNextAgentOrdinal = 1;
	std::array<FVisionProviderSetup, 4> VisionInitialProviders{};
	std::uint32_t VisionInitialProviderCount = 0;
	std::uint32_t PerceptionInitialBudget = 0;
	bool bPerceptionRecording = false;
	FRuntimeReplayInitialSeeds RuntimeInitialSeeds;
	FRuntimeReplayTopology RuntimeInitialTopology;
	std::uint32_t RuntimeInitialBudget = 0;
	bool bRuntimeRecording = false, bRuntimeReplay = false;
#if defined(NEXUS_AI_RUNTIME_TEST_HOOKS)
	std::atomic_uint8_t TestCutoffGate{0};
	std::atomic_uint8_t TestSpatialCatalogGate{0};
#endif
};
}
