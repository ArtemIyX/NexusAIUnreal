#pragma once

#include "AIRuntime/RuntimeConfig.h"
#include "AIRuntime/RuntimeStage.h"
#include "RuntimeAdmissionState.h"
#include "RuntimeUtilityState.h"
#include "RuntimeSpatialState.h"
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
	[[nodiscard]] std::size_t FindStage(std::uint64_t Id) const noexcept;
	[[nodiscard]] std::span<std::byte> PublicationBuffer(std::size_t Index, std::uint8_t Buffer) noexcept;
	[[nodiscard]] std::span<const std::byte> PublicationBuffer(std::size_t Index, std::uint8_t Buffer) const noexcept;

	[[nodiscard]] ERuntimeStatus FindAgent(FAgentHandle Handle, std::size_t& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus FindAgentSlot(FAgentRegistration Registration, std::size_t& Out) const noexcept;
	void CommitAgent(std::size_t Index, FAgentRegistration Registration, bool bUtility, FAgentRegistrationResult& Out) noexcept;
	void RemoveAgentAt(std::size_t Index) noexcept;
	void RemoveConnectionAgents(FAgentSourceKey Source) noexcept;
	[[nodiscard]] ERuntimeStatus FindUtility(FAgentHandle Handle, std::size_t& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus RemoveAgent(FAgentHandle Handle) noexcept;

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
	std::uint64_t NextSpatialTileIncarnation = 1;
	std::uint64_t NextSpatialProviderIncarnation = 1;
	std::uint64_t NextSpatialPinOrdinal = 1;
	std::uint64_t NextSpatialQueryIncarnation = 1;
#if defined(NEXUS_AI_RUNTIME_TEST_HOOKS)
	std::atomic_uint8_t TestCutoffGate{0};
	std::atomic_uint8_t TestSpatialCatalogGate{0};
#endif
};
}
