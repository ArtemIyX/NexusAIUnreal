#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AITransport/OwnedMessageLane.h"
#include "AIRuntime/RuntimeConfig.h"
#include "AIRuntime/RuntimePerceptionReplay.h"
#include "AIRuntime/RuntimeReplay.h"
#include "AIRuntime/RuntimeSpatialReplay.h"
#include "AIRuntime/RuntimeUtilityReplay.h"
#include "AIRuntime/RuntimeStage.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <atomic>

namespace Nexus::AITransport { class FEndpointRegistry; class FProducerPort; }

namespace Nexus::AIRuntime
{
struct FInstanceState;
class FRuntimeExecutionSession;

// Calls may come from any thread. Overlap returns Busy; a host must stop and join all callers before destruction.
class NEXUSAIRUNTIME_API FRuntimeInstance
{
public:
	FRuntimeInstance() noexcept;
	~FRuntimeInstance() noexcept;

	FRuntimeInstance(const FRuntimeInstance&) = delete;
	FRuntimeInstance& operator=(const FRuntimeInstance&) = delete;
	FRuntimeInstance(FRuntimeInstance&&) = delete;
	FRuntimeInstance& operator=(FRuntimeInstance&&) = delete;

	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeConfig& Config, FRuntimeCapacity& Out,
		std::span<const FStageRegistration> Stages = {}, std::span<const FStageEdge> Edges = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeConfig& Config, std::span<const FStageRegistration> Stages = {},
		std::span<const FStageEdge> Edges = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Start(FRuntimeOwner& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ValidateOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] ERuntimeStatus Advance(FRuntimeOwner Owner, double DeltaSeconds, FRuntimeAdvanceResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus StepTicks(FRuntimeOwner Owner, std::uint64_t Count, FRuntimeAdvanceResult& Out) noexcept;
	// Ready means accepted advancement. Stage and scheduler failures are reported in Out without undoing completed ticks.
	[[nodiscard]] ERuntimeStatus WakeStage(FRuntimeOwner Owner, std::uint64_t Id) noexcept;
	[[nodiscard]] ERuntimeStatus SetStageBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept;
	[[nodiscard]] ERuntimeStatus ReadStageObservation(FRuntimeOwner Owner, std::uint64_t Id, FStageObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyStagePublication(FRuntimeOwner Owner, std::uint64_t Id,
		std::span<std::byte> Bytes, FStagePublication& Out) const noexcept;
	// Mutations require the current running manual owner. Reads also accept its stopped history token.
	// Prepare invalidates all handles; logical incarnations never repeat across Prepare or Reset in this instance.
	[[nodiscard]] ERuntimeStatus RegisterAgent(FRuntimeOwner Owner, FAgentRegistration Registration, FAgentRegistrationResult& Out) noexcept;
	[[nodiscard]] ERuntimeStatus RemoveAgent(FRuntimeOwner Owner, FAgentHandle Handle) noexcept;
	[[nodiscard]] ERuntimeStatus ResolveAgent(FRuntimeOwner Owner, FAgentLogicalKey Key, FAgentHandle& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus ReadAgent(FRuntimeOwner Owner, FAgentHandle Handle, FAgentLogicalKey& Out) const noexcept;
	[[nodiscard]] FUtilityServiceStatus RegisterUtilityAgent(FRuntimeOwner Owner, FAgentRegistration Registration,
		FUtilityAgentDefinition Definition, FAgentRegistrationResult& Out) noexcept;
	[[nodiscard]] FUtilityServiceStatus SetUtilityPreferredProfile(FRuntimeOwner Owner, FAgentHandle Handle, Utility::FUtilityRuntimeProfileLease Profile) noexcept;
	[[nodiscard]] FUtilityServiceStatus SetUtilityFacts(FRuntimeOwner Owner, FAgentHandle Handle, std::span<const Utility::FUtilityFactSample> Facts, bool bWake = true) noexcept;
	[[nodiscard]] FUtilityServiceStatus SetUtilityTargets(FRuntimeOwner Owner, FAgentHandle Handle, std::uint64_t Sequence, std::span<const Utility::FUtilityTargetSample> Targets) noexcept;
	[[nodiscard]] FUtilityServiceStatus WakeUtilityAgent(FRuntimeOwner Owner, FAgentHandle Handle) noexcept;
	[[nodiscard]] FUtilityServiceStatus CompleteUtilityOption(FRuntimeOwner Owner, FAgentHandle Handle) noexcept;
	[[nodiscard]] FUtilityServiceStatus SetUtilityFar(FRuntimeOwner Owner, FAgentHandle Handle, bool bFar) noexcept;
	[[nodiscard]] FUtilityServiceStatus SetUtilityBudget(FRuntimeOwner Owner, std::uint32_t Budget) noexcept;
	// Reads allow current manual ownership (paused/running) or stopped history ownership. Hosts use copied stage output/endpoint replies.
	[[nodiscard]] ERuntimeStatus ReadUtilityObservation(FRuntimeOwner Owner, FAgentHandle Handle, FUtilityServiceAgentObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyUtilityHistory(FRuntimeOwner Owner, FAgentHandle Handle, std::span<FUtilityDecisionRecord> Records, std::size_t& OutCount) const noexcept;

	[[nodiscard]] ERuntimeStatus AcquireUtilityPublisher(FRuntimeOwner Owner, FUtilityRevisionPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus AcquireFoliagePublisher(FRuntimeOwner Owner, FRuntimeFoliagePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus AttachVisionProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor, FProviderDataLease Context,
		AITransport::FOwnedMessageProducer&& Producer, FVisionProviderHandle& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionScene(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FRuntimeFoliageKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionSceneVisibility(FRuntimeOwner Owner, std::span<FFoliageSceneVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionVisionDispatch(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FVisionDispatchRecord& Out, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquirePlanningProgramPublisher(FRuntimeOwner Owner, FPlanningProgramPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FRuntimePlanningProgramKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlanningProgramVisibility(FRuntimeOwner Owner, std::span<FPlanningProgramVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPlans(FRuntimeOwner Owner, std::span<FRuntimePlanningPlanValue> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireHfsmProgramPublisher(FRuntimeOwner Owner, FHfsmProgramPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FRuntimeHfsmProgramKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyHfsmProgramVisibility(FRuntimeOwner Owner, std::span<FHfsmProgramVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyActionIntentionJournal(FRuntimeOwner Owner, std::span<FRuntimeActionIntention> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireConditionBundlePublisher(FRuntimeOwner Owner, FConditionBundlePublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyConditionBundleRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		ConditionVM::FConditionBundleKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyConditionBundleVisibility(FRuntimeOwner Owner, std::span<FConditionBundleVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus AcquireBeliefNavigationPublisher(FRuntimeOwner Owner, FBeliefNavigationPublisher& Out) noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		Beliefs::FBeliefNavigationKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPerceptionNavigationVisibility(FRuntimeOwner Owner, std::span<FBeliefNavigationVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus BeginRuntimeRecording(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ReadRuntimeReplaySetup(FRuntimeOwner Owner, FRuntimeReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus PrepareRuntimeReplay(FRuntimeOwner Owner, const FRuntimeReplaySetup& Setup, const FRuntimeReplayInputsView& Inputs) noexcept;
	[[nodiscard]] ERuntimeStatus BeginPerceptionRecording(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ReadPerceptionReplaySetup(FRuntimeOwner Owner, FPerceptionReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus PreparePerceptionReplay(FRuntimeOwner Owner, const FPerceptionReplaySetup& Setup,
		std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> Controls,
		std::span<const FPerceptionReplayScene> Scenes = {}, std::span<const FFoliageSceneVisibility> Visibility = {},
		std::span<const FVisionReplayDispatch> Dispatches = {},
		std::span<const FPerceptionReplayNavigation> Navigation = {}, std::span<const FBeliefNavigationVisibility> NavigationVisibility = {},
		std::span<const FPerceptionReplayConditionBundle> ConditionBundles = {}, std::span<const FConditionBundleVisibility> ConditionVisibility = {},
		std::span<const FPerceptionReplayHfsmProgram> HfsmPrograms = {}, std::span<const FHfsmProgramVisibility> HfsmVisibility = {},
		std::span<const FPerceptionReplayPlanningProgram> PlanningPrograms = {}, std::span<const FPlanningProgramVisibility> PlanningVisibility = {}) noexcept;
	[[nodiscard]] ERuntimeStatus BeginUtilityRecording(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ReadUtilityReplaySetup(FRuntimeOwner Owner, FUtilityReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogVisibility(FRuntimeOwner Owner, std::span<FUtilityCatalogVisibility> Out, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyUtilityCatalogRevision(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FUtilityRevisionKey& OutKey, std::size_t& OutWritten) const noexcept;
	// Complete empty-directory tick-zero session only. Manifest order and catalog visibility are recorded domain inputs.
	[[nodiscard]] ERuntimeStatus PrepareUtilityReplay(FRuntimeOwner Owner, const FUtilityReplaySetup& Setup,
		std::span<const FUtilityReplayRevisionView> Manifest, std::span<const FUtilityCatalogVisibility> Visibility,
		std::span<const FAdmissionReplayRecord> Records, std::span<const FAdmissionControlRecord> Controls = {}) noexcept;

	[[nodiscard]] FSpatialServiceResult RegisterSpatialTile(FRuntimeOwner Owner, FSpatialTileDefinition Definition, FSpatialTileHandle& Out) noexcept;
	[[nodiscard]] FSpatialServiceResult RequestSpatialCoverRevision(FRuntimeOwner Owner, FSpatialTileHandle Handle,
		const Spatial::FSpatialRevision& Revision, FSpatialRequestProviders Providers) noexcept;
	[[nodiscard]] FSpatialServiceResult RetireSpatialTile(FRuntimeOwner Owner, FSpatialTileHandle Handle) noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialServiceDiagnostics(FRuntimeOwner Owner, FSpatialServiceDiagnostics& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialTile(FRuntimeOwner Owner, FSpatialTileHandle Handle, FSpatialTileObservation& Out) const noexcept;
	[[nodiscard]] FSpatialServiceResult AcquireSpatialCover(FRuntimeOwner Owner, FSpatialTileHandle Handle,
		const Spatial::FSpatialRevision& Expected, Spatial::FSpatialCoverLease& Out) const noexcept;
	[[nodiscard]] FSpatialServiceResult QueueSpatialTerrain(FRuntimeOwner Owner, FSpatialTileHandle Handle,
		const Spatial::FSpatialRevision& Revision, const Spatial::FSpatialTerrainGrid& Grid,
		std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept;
	[[nodiscard]] FSpatialServiceResult AcquireSpatialTerrain(FRuntimeOwner Owner, FSpatialTileHandle Handle,
		const Spatial::FSpatialRevision& Expected, Spatial::FSpatialTerrainLease& Out) const noexcept;
	// Cold paused tick-zero attachment. The port must be fresh, quiescent and never previously sent.
	[[nodiscard]] FSpatialServiceResult AttachSpatialProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor,
		AITransport::FProducerPort&& Outbound, FSpatialProviderHandle& Out) noexcept;
	[[nodiscard]] FSpatialServiceResult ActivateSpatialProvider(FRuntimeOwner Owner, FSpatialProviderHandle Handle, bool bActivate, bool bReplace = false) noexcept;
	[[nodiscard]] ERuntimeStatus AcquireSpatialSourcePublisher(FRuntimeOwner Owner, FSpatialSourcePublisher& Out) noexcept;
	// Keep the caller-owned lane controller open until detach or Stop. Failed publication invalidates recording export.
	[[nodiscard]] FSpatialServiceResult AttachSpatialQueryProvider(FRuntimeOwner Owner, FProviderDescriptor Descriptor,
		AITransport::FOwnedMessageProducer&& Outbound, FSpatialProviderHandle& Out) noexcept;
	[[nodiscard]] ERuntimeStatus AcquireSpatialExposurePublisher(FRuntimeOwner Owner, FSpatialExposurePublisher& Out) noexcept;
	[[nodiscard]] FSpatialServiceResult SubmitSpatialQuery(FRuntimeOwner Owner, const FSpatialRuntimeQueryRequest& Request, FSpatialQueryHandle& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle, FSpatialQueryObservation& Out) const noexcept;
	[[nodiscard]] FSpatialServiceResult PollSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle, FSpatialRuntimeQueryResult& Out) const noexcept;
	[[nodiscard]] FSpatialServiceResult CancelSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle) noexcept;
	[[nodiscard]] FSpatialServiceResult ReleaseSpatialQuery(FRuntimeOwner Owner, FSpatialQueryHandle Handle) noexcept;
	[[nodiscard]] ERuntimeStatus BeginSpatialRecording(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ReadSpatialReplaySetup(FRuntimeOwner Owner, FSpatialReplaySetup& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialSourceRevision(FRuntimeOwner Owner, std::uint32_t Index,
		std::span<std::byte> Bytes, FSpatialSourceKey& OutKey, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialExposureRevision(FRuntimeOwner Owner, std::uint32_t Index,
		std::span<std::byte> Bytes, FSpatialExposureKey& OutKey, std::size_t& OutWritten, std::uint32_t* OutStorageOrdinal = nullptr) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialSourceVisibility(FRuntimeOwner Owner, std::span<FSpatialSourceVisibility> Values, std::size_t& OutCount) const noexcept;
	[[nodiscard]] ERuntimeStatus CopySpatialDispatch(FRuntimeOwner Owner, std::uint32_t Index, std::span<std::byte> Bytes,
		FSpatialDispatchRecord& Out, std::size_t& OutWritten) const noexcept;
	[[nodiscard]] ERuntimeStatus PrepareSpatialReplay(FRuntimeOwner Owner, const FSpatialReplaySetup& Setup,
		std::span<const FSpatialReplaySource> Manifest, std::span<const FSpatialSourceVisibility> Visibility,
		std::span<const FSpatialReplayDispatch> Dispatches, std::span<const FAdmissionReplayRecord> Records,
		std::span<const FAdmissionControlRecord> Controls = {}, std::span<const FSpatialReplayExposure> Exposures = {}) noexcept;

	// Manual paused control transfer only. Caller relinquishes all raw control aliases on success.
	// Owned transport shuts down permanently at Stop; restart requires fresh Prepare. Legacy unowned restart is unchanged.
	[[nodiscard]] ERuntimeStatus AdoptEndpointRegistry(FRuntimeOwner Owner, RuntimeSupport::TUnique<AITransport::FEndpointRegistry>&& Registry) noexcept;
	[[nodiscard]] ERuntimeStatus AttachRequestServer(FRuntimeOwner Owner, AITransport::FRequestReader&& Reader,
		AITransport::FReplyWriter&& Writer) noexcept;
	[[nodiscard]] ERuntimeStatus DetachRequestServer(FRuntimeOwner Owner, std::uint64_t Source) noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionTrace(FRuntimeOwner Owner, std::uint64_t Source,
		FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus TryExtractAdmissionControl(FRuntimeOwner Owner, FAdmissionControlRecord& Out) noexcept;
	// Cold replay requires tick zero with no live bindings, matching stages and initial configuration.
	// Records and controls are copied transactionally and must cover a complete bounded Start-to-first-Stop
	// session, including ordered close/stop controls. History after a post-Stop restart is excluded.
	[[nodiscard]] ERuntimeStatus PrepareAdmissionReplay(FRuntimeOwner Owner, std::span<const FAdmissionReplayRecord> Records,
		std::span<const FAdmissionControlRecord> Controls = {}) noexcept;
	[[nodiscard]] ERuntimeStatus Pause(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus Resume(FRuntimeOwner Owner) noexcept;
	// Always finishes safe shutdown. Hook errors map to StageShutdownFailure; exact failures remain observable.
	[[nodiscard]] ERuntimeStatus Stop() noexcept;
	[[nodiscard]] ERuntimeStatus Reset() noexcept;
	[[nodiscard]] ERuntimeStatus TryObserve(FRuntimeObservation& Out) const noexcept;

private:
	friend class FRuntimeExecutionSession;
	friend struct Tests::FRuntimeAgentTestAccess;
	[[nodiscard]] bool HasOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] bool HasHistoryOwner(FRuntimeOwner Owner) const noexcept;
	[[nodiscard]] ERuntimeStatus ClaimHost(FRuntimeOwner Previous, FRuntimeOwner& Out, FRuntimeConfig& OutConfig, bool bResume) noexcept;
	[[nodiscard]] ERuntimeStatus ReleaseHost(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus StopOwned(FRuntimeOwner Owner) noexcept;
	[[nodiscard]] ERuntimeStatus ObserveOwned(FRuntimeOwner Owner, FRuntimeObservation& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus CopyPublicationOwned(FRuntimeOwner Owner, std::uint64_t Id, std::span<std::byte> Bytes, FStagePublication& Out, bool bHost) const noexcept;

	RuntimeSupport::TUnique<FInstanceState> State;
	const std::uint64_t Identity;
	std::uint64_t Epoch = 0;
	std::uint64_t DirectoryEpoch = 0;
	std::uint64_t SavedNextAgentOrdinal = 1;
	FRuntimeStimulusSeeds SavedStimulusSeeds;
	FRuntimeHearingSeeds SavedHearingSeeds;
	FRuntimeVisionSeeds SavedVisionSeeds;
	FRuntimeCognitionSeeds SavedCognitionSeeds;
	FRuntimeBlackboardSeeds SavedBlackboardSeeds;
	FRuntimeActionsSeeds SavedActionsSeeds;
	FRuntimePlanningSeeds SavedPlanningSeeds;
	std::uint64_t SavedNextSpatialTileIncarnation = 1;
	std::uint64_t SavedNextSpatialProviderIncarnation = 1;
	std::uint64_t SavedNextSpatialPinOrdinal = 1;
	std::uint64_t SavedNextSpatialQueryIncarnation = 1;
	ERuntimeLifecycle Lifecycle = ERuntimeLifecycle::Unprepared;
	std::atomic_uint64_t HostClaimEpoch{0};
	mutable std::atomic_flag Operation = ATOMIC_FLAG_INIT;
};
}
