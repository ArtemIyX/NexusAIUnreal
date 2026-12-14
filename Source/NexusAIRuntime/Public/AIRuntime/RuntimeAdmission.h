#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AITransport/RequestPorts.h"

namespace Nexus::AIRuntime
{
// All limits are prepared per source. TraceRecordsPerStream=0 disables recording and its byte arena.
// Closed stream slots are reusable after their trace and close-control history has been extracted.
struct FRuntimeAdmissionConfig
{
	std::uint32_t MaxStreams = 8;
	std::uint32_t MaxPendingPerStream = 16;
	std::uint32_t IntakePerStream = 8;
	std::uint32_t StageAdmissionsPerStream = 8;
	std::uint64_t MaxFutureTicks = 1024;
	std::uint32_t TraceRecordsPerStream = 0;
	std::uint32_t MaxBudgetControls = 64;
	std::uint32_t MaxReplayRecords = 0;
	std::uint32_t MaxRequestBytes = 4096;
	std::uint32_t MaxReplyBytes = 4096;
	std::uint32_t MaxSnapshotBytes = 65536;
	std::uint32_t MaxSnapshotClonesPerRequest = 2;
	bool operator==(const FRuntimeAdmissionConfig&) const = default;
};

struct FRuntimeRequestKey
{
	std::uint64_t Source = 0;
	std::uint64_t Generation = 0;
	std::uint64_t Sequence = 0;
	// Logical pair generation separates reconnects that preserve endpoint generations.
	std::uint64_t Connection = 0;
	bool operator==(const FRuntimeRequestKey&) const = default;
};

// Borrowed views expire when Execute returns. Logical identity is stable across replay; transport ticket identities are not exposed.
struct FRuntimeRequestView
{
	FRuntimeRequestKey Key;
	std::uint64_t OriginalTargetTick = 0;
	std::uint64_t EffectiveTargetTick = 0;
	std::uint64_t IntakeTick = 0;
	std::uint32_t Schema = 0;
	std::span<const std::byte> Payload;
	bool bHasSnapshot = false;
	std::uint32_t SnapshotSchema = 0;
	std::uint64_t SnapshotRevision = 0;
	std::span<const std::byte> SnapshotBytes;
	std::uint32_t ReplyCapacity = 0;
};

enum class EAdmissionBoundary : std::uint8_t
{
	BeforeStages,
	AfterStage,
	AfterTickStop,
	AfterTickClose
};

// Explicit canonical fields; do not compare object representations or process/storage identities.
struct FAdmissionTraceRecord
{
	FRuntimeRequestKey Key;
	std::uint64_t OriginalTargetTick = 0;
	std::uint64_t EffectiveTargetTick = 0;
	std::uint64_t IntakeTick = 0;
	std::uint64_t IntakeOrdinal = 0;
	std::optional<std::uint64_t> StageAdmissionTick;
	std::optional<std::uint64_t> CancelAdmissionTick;
	std::uint64_t CompletionTick = 0;
	std::uint64_t TerminalOrdinal = 0;
	std::uint64_t Route = 0;
	std::uint32_t Schema = 0;
	std::uint32_t ReplySchema = 0;
	AITransport::ERequestOutcome Outcome = AITransport::ERequestOutcome::Completed;
	EAdmissionBoundary Boundary = EAdmissionBoundary::BeforeStages;
	EAdmissionBoundary IntakeBoundary = EAdmissionBoundary::BeforeStages;
	std::uint32_t RequestBytes = 0;
	std::uint32_t ReplyBytes = 0;
	bool bInputSnapshot = false;
	std::uint32_t InputSnapshotSchema = 0;
	std::uint64_t InputSnapshotRevision = 0;
	std::uint32_t InputSnapshotBytes = 0;
	std::uint32_t CloneBudget = 0;
	std::uint32_t ReplyCapacity = 0;
	std::uint32_t SnapshotCapacity = 0;
	bool bReplySnapshot = false;
	std::uint32_t ReplySnapshotSchema = 0;
	std::uint64_t ReplySnapshotRevision = 0;
	std::uint32_t ReplySnapshotBytes = 0;
	bool operator==(const FAdmissionTraceRecord&) const = default;
};

struct FAdmissionTraceBuffers
{
	std::span<std::byte> Request;
	std::span<std::byte> InputSnapshot;
	std::span<std::byte> Reply;
	std::span<std::byte> ReplySnapshot;
};

struct FAdmissionReplayRecord
{
	FAdmissionTraceRecord Record;
	std::span<const std::byte> Request;
	std::span<const std::byte> InputSnapshot;
	std::span<const std::byte> Reply;
	std::span<const std::byte> ReplySnapshot;
};

// Budget and wake Tick=N apply before tick N+1. StreamClose is captured before stages at N;
// AfterTickClose and Stop apply after stages at N. Order preserves owner calls at the same tick.
enum class EAdmissionControlKind : std::uint8_t
{
	StageBudget,
	WakeStage,
	StreamClose,
	AfterTickClose,
	Stop
};
struct FAdmissionControlRecord
{
	EAdmissionControlKind Kind = EAdmissionControlKind::StageBudget;
	std::uint64_t Tick = 0;
	std::uint64_t Source = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Budget = 0;
	std::uint64_t Stage = 0;
	std::uint64_t Order = 0;
	std::uint64_t Connection = 0;
	bool operator==(const FAdmissionControlRecord&) const = default;
};

struct FAdmissionObservation
{
	std::uint64_t Intake = 0;
	std::uint64_t StageAdmissions = 0;
	std::uint64_t Terminals = 0;
	std::uint64_t IgnoredControls = 0;
	std::uint64_t TransportFailures = 0;
	std::uint64_t ReplayMismatches = 0;
	std::uint32_t AttachedStreams = 0;
	std::uint32_t Pending = 0;
	std::uint32_t Recorded = 0;
	bool bReplay = false;
	bool operator==(const FAdmissionObservation&) const = default;
};
}
