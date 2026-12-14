#pragma once
#include "AIRuntime/RuntimeBlackboard.h"
#include "AIRuntime/RuntimeHfsmProgram.h"
#include "AIRuntime/RuntimeReservationResources.h"
#include "Reservations/Data/Enums/ReservationStatus.h"
#include "Reservations/Data/Enums/ReservationSlotState.h"
#include "Hfsm/Data/Structs/HfsmResult.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::AIRuntime
{
inline constexpr std::uint64_t ActionsStageId = 9;
inline constexpr std::size_t ActionsCommandBytes = 4096, ActionsReplyBytes = 2048, ActionsMaxFrameBytes = 65536;
inline constexpr std::size_t ActionsMaxIntentionRead = 8, ActionsMaxResourceRead = 8;
inline constexpr std::size_t ActionsMaxResources = 128, ActionsMaxReservationSlots = 512;
inline constexpr std::uint64_t ActionsMaxLeaseTicks = 700;
struct FRuntimeActionsConfig
{
	bool bHfsmEnabled = false, bReservationsEnabled = false;
	std::uint32_t MaxSources = 4, MaxMachines = 32, MaxMachinesPerSource = 8, MaxBindingsPerMachine = 64;
	std::uint32_t MaxInvocations = 256, MaxInvocationsPerSource = 128, BeginJournalPerPeer = 128;
	std::uint32_t MachineStepsPerSource = 4, MachineStepsPerTick = 16, GuardInstructionsPerTick = 65536;
	std::uint32_t MaxOutputBytes = 65536;
	std::size_t MaxReservedBytes = 8 * 1024 * 1024;
	FRuntimeReservationResourcesLease Resources;
	[[nodiscard]] NEXUSAIRUNTIME_API bool operator==(const FRuntimeActionsConfig&) const noexcept;
};
struct FRuntimeActionsSeeds
{
	std::uint64_t NextMachine = 1, NextLease = 1, NextInvocation = 1, NextEvent = 1;
	bool operator==(const FRuntimeActionsSeeds&) const = default;
};
struct FRuntimeMachineKey
{
	FAgentLogicalKey Subject;
	std::uint64_t Id = 0, Incarnation = 0;
	bool operator==(const FRuntimeMachineKey&) const = default;
};
struct FRuntimeReservationLeaseKey
{
	FAgentLogicalKey Subject;
	Reservations::FReservationKey Resource;
	std::uint64_t Ordinal = 0;
	bool operator==(const FRuntimeReservationLeaseKey&) const = default;
};
struct FRuntimeActionInvocationKey
{
	FRuntimeMachineKey Machine;
	FRuntimeHfsmProgramKey Program;
	std::uint32_t Binding = 0;
	std::uint64_t Ordinal = 0;
	bool operator==(const FRuntimeActionInvocationKey&) const = default;
};
enum class EActionDisposition : std::uint8_t
{
	Ready, AlreadyOwned, DuplicateSubject, DuplicateMachine, UnknownProgram, StaleSubject, StaleMachine, StaleLease,
	StaleInvocation, Forbidden, InvalidValue, InvalidBinding, StaleRevision, Capacity, BudgetDeferred, BudgetTooSmall,
	EvaluationFailed, IdentityExhausted, HistoryReleased, InvalidCursor, Closed, Unsupported
};
enum class ERuntimeActionCommand : std::uint8_t
{
	RegisterSubject, RemoveSubject, BindMachine, ReplaceMachine, RemoveMachine, StartMachine, StopMachine, SignalEvents,
	CompleteAction, Claim, Renew, Release, ReadMachine, ReadReservations, ReadIntentionsAfter, ReleaseIntentionsThrough, ReadCounters
};
enum class ERuntimeActionResult : std::uint8_t { Success, Failure };
enum class ERuntimeActionIntentionKind : std::uint8_t { Begin, Cancel };
enum class ERuntimeActionCancelReason : std::uint8_t { Transition, Stopped, AgentRemoved, SourceClosed, PeerClosed, Shutdown, InvalidBinding };
struct FRuntimeActionIntention
{
	std::uint64_t Sequence = 0, Tick = 0;
	ERuntimeActionIntentionKind Kind = ERuntimeActionIntentionKind::Begin;
	ERuntimeActionCancelReason Reason = ERuntimeActionCancelReason::Transition;
	FAgentSourceKey Destination;
	FRuntimeActionInvocationKey Invocation;
	std::uint64_t Action = 0;
	std::uint8_t ParameterCount = 0;
	std::array<std::byte, ActionParameterBytes> Parameters{};
	bool operator==(const FRuntimeActionIntention&) const = default;
};
struct FRuntimeActionCommand
{
	ERuntimeActionCommand Kind = ERuntimeActionCommand::ReadCounters;
	FAgentLogicalKey Subject;
	FRuntimeMachineKey Machine;
	FRuntimeHfsmProgramKey Program;
	FRuntimeBoardKey AgentBoard, SquadBoard;
	FAgentSourceKey ActionPeer;
	std::uint64_t ExpectedEpoch = 0, Events = 0;
	ConditionVM::FConditionEventMask ConditionEvents = 0;
	FRuntimeActionInvocationKey Invocation;
	ERuntimeActionResult Result = ERuntimeActionResult::Success;
	FRuntimeReservationLeaseKey Lease;
	Reservations::FReservationKey Resource;
	std::uint64_t LeaseTicks = 0, Cursor = 0;
	std::int32_t Priority = 0;
	std::uint32_t Limit = 8;
};
struct FRuntimeActionCounters
{
	std::uint64_t Starts = 0, Steps = 0, Stops = 0, Deferred = 0, GuardErrors = 0;
	std::uint64_t Begins = 0, Cancels = 0, Completions = 0, DisconnectDiscards = 0;
	bool operator==(const FRuntimeActionCounters&) const = default;
};
struct FRuntimeMachineObservation
{
	FRuntimeMachineKey Key;
	FRuntimeHfsmProgramKey Program;
	bool bRunning = false;
	HFSM::EHfsmStatus Status = HFSM::EHfsmStatus::Idle;
	HFSM::FHfsmStateId ActiveLeaf = HFSM::FHfsmLimits::InvalidId;
	HFSM::FHfsmTransitionId Transition = HFSM::FHfsmLimits::InvalidId;
	std::uint64_t LastTick = 0, GuardEpoch = 0;
	EActionDisposition Disposition = EActionDisposition::Ready;
	ConditionVM::FConditionEvalDiagnostic GuardDiagnostic;
};
struct FRuntimeReservationObservation
{
	Reservations::FReservationKey Resource;
	std::uint32_t Slot = 0;
	Reservations::EReservationSlotState State = Reservations::EReservationSlotState::Free;
	FRuntimeReservationLeaseKey Lease;
	std::uint64_t ExpiryTick = 0;
	std::int32_t Priority = 0;
	bool operator==(const FRuntimeReservationObservation&) const = default;
};
struct FRuntimeActionReply
{
	ERuntimeActionCommand Kind = ERuntimeActionCommand::ReadCounters;
	EActionDisposition Disposition = EActionDisposition::Unsupported;
	Reservations::EReservationStatus ReservationStatus = Reservations::EReservationStatus::Success;
	std::uint64_t Tick = 0;
	FAgentLogicalKey Subject;
	FRuntimeMachineObservation Machine;
	FRuntimeReservationLeaseKey Lease;
	FRuntimeActionCounters Counters;
	std::uint64_t ReleasedThrough = 0, HighestEmitted = 0, EndCursor = 0;
	std::span<const FRuntimeActionIntention> Intentions;
	std::span<const FRuntimeReservationObservation> Reservations;
};
struct FRuntimeActionsFrame
{
	std::uint64_t Tick = 0;
	FRuntimeActionCounters Counters;
	std::span<const FRuntimeMachineObservation> Machines;
	std::span<const FRuntimeReservationObservation> Reservations;
};
}
