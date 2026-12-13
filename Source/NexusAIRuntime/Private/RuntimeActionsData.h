#pragma once
#include "RuntimeActionsState.h"
#include "RuntimeHfsmProgramCodec.h"
#include "RuntimeHfsmProgramCatalogState.h"
#include "RuntimeConditionBundleCatalogState.h"
#include "Reservations/ReservationTable.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t NoActionIndex = UINT32_MAX;
struct FRuntimeActionSource
{
	FAgentSourceKey Key;
	std::uint64_t Released = 0, Highest = 0;
	std::uint32_t Steps = 0, NextMachine = 0;
	bool bUsed = false, bClosed = false;
};
struct FRuntimeActionMachine
{
	FRuntimeActionMachine() noexcept {}
	FRuntimeHfsmProgramLease Program;
	ConditionVM::FConditionBundleLease Conditions;
	HFSM::FHfsmInstance Kernel;
	FRuntimeMachineObservation Observation;
	FRuntimeBoardKey Agent, Squad;
	FAgentSourceKey Peer;
	FRuntimeHfsmCallbackContext Callback;
	std::uint64_t Events = 0, LastAttemptTick = 0;
	std::uint32_t ConditionEvents = 0;
	bool bUsed = false, bCompletionWake = false;
};
struct FRuntimeActionInvocation
{
	FRuntimeActionInvocationKey Key;
	FAgentSourceKey Peer;
	FRuntimeActionIntention Cancel;
	std::uint64_t BeginSequence = 0;
	bool bUsed = false, bActive = false, bResultReady = false, bSucceeded = false, bCancelPending = false;
};
struct FRuntimeActionJournalRow { FRuntimeActionIntention Value; bool bUsed = false; };
struct FRuntimeActionLeaseRow { FRuntimeReservationLeaseKey Key; Reservations::FReservationHandle Handle; };
struct FRuntimeActionsData
{
	FRuntimeActionsData() noexcept {}
	FRuntimeActionsState* Owner = nullptr;
	FRuntimeActionsConfig Config;
	FRuntimeActionsSeeds Seeds;
	FRuntimeHfsmProgramCatalogState* Programs = nullptr;
	FRuntimeConditionBundleCatalogState* Conditions = nullptr;
	Reservations::FReservationTable Table;
	HFSM::FHfsmInstance CandidateKernel;
	RuntimeSupport::FBuffer<FRuntimeActionSource> Sources;
	RuntimeSupport::FBuffer<FRuntimeActionMachine> Machines;
	RuntimeSupport::FBuffer<FRuntimeActionInvocation> Invocations;
	RuntimeSupport::FBuffer<FRuntimeActionJournalRow> Begins;
	RuntimeSupport::FBuffer<std::uint32_t> BindingInvocations;
	RuntimeSupport::FBuffer<FRuntimeCallbackBinding> CallbackBindings;
	RuntimeSupport::FBuffer<FRuntimeCachedGuard> CachedGuards;
	RuntimeSupport::FBuffer<FRuntimeDeferredAction> Operations;
	RuntimeSupport::FBuffer<FRuntimeActionLeaseRow> Leases;
	RuntimeSupport::FBuffer<Reservations::FReservationSlotSnapshot> Snapshots;
	RuntimeSupport::FBuffer<FRuntimeMachineObservation> OutputMachines;
	RuntimeSupport::FBuffer<FRuntimeReservationObservation> OutputReservations;
	RuntimeSupport::FBuffer<std::byte> Output;
	std::array<FRuntimeActionIntention, ActionsMaxIntentionRead> ReplyIntentions;
	std::array<FRuntimeReservationObservation, ActionsMaxResourceRead> ReplyReservations;
	std::array<std::byte, ActionsReplyBytes> ReplyBytes;
	FRuntimeActionCounters Counters;
	std::uint64_t Tick = 0, ReservedCancels = 0;
	std::uint32_t VisiblePrefix = 0, NextSource = 0, Steps = 0;
	std::uint64_t Instructions = 0;
	bool bClosed = false, bStopping = false, bPristine = true;
	ERuntimeActionCancelReason CancelReason = ERuntimeActionCancelReason::Transition;
	[[nodiscard]] std::uint32_t Source(FAgentSourceKey, bool Create) noexcept;
	[[nodiscard]] std::uint32_t Find(FRuntimeMachineKey) const noexcept;
	[[nodiscard]] bool CanAddSources(FAgentSourceKey, FAgentSourceKey = {}) const noexcept;
	[[nodiscard]] std::span<std::uint32_t> Bindings(std::uint32_t) noexcept;
	void Stop(std::uint32_t, ERuntimeActionCancelReason, bool Remove) noexcept;
	void EndInvocation(std::uint32_t, ERuntimeActionCancelReason) noexcept;
	void CollectInvocation(std::uint32_t) noexcept;
	void DropClosedSource(std::uint32_t) noexcept;
	[[nodiscard]] EActionDisposition ReadIntentions(FAgentSourceKey, std::uint64_t Cursor, std::uint32_t Limit, FRuntimeActionReply&) noexcept;
	[[nodiscard]] EActionDisposition ReleaseIntentions(FAgentSourceKey, std::uint64_t Cursor) noexcept;
	[[nodiscard]] EActionDisposition Preflight(std::uint32_t, FStageContext&, bool Start) noexcept;
	[[nodiscard]] EActionDisposition PreflightOperations(std::uint32_t) const noexcept;
	void PrepareCallback(std::uint32_t) noexcept;
	void CommitCallback(std::uint32_t) noexcept;
	void Advance(std::uint32_t, FStageContext&, bool Start) noexcept;
	[[nodiscard]] FRuntimeActionReply Command(FStageContext&, FAgentSourceKey, const FRuntimeActionCommand&) noexcept;
	[[nodiscard]] ERuntimeStatus Reply(FStageContext&, FRuntimeRequestKey, const FRuntimeActionReply&) noexcept;
	void SyncReservations() noexcept;
	[[nodiscard]] std::uint32_t LeaseIndex(FRuntimeReservationLeaseKey) const noexcept;
	void RemoveSubject(FAgentLogicalKey) noexcept;
	void Gather() noexcept;
	std::uint32_t MachineCount = 0, ReservationCount = 0;
};
}
