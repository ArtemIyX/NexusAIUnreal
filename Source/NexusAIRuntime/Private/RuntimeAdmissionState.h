#pragma once

#include "AIRuntime/RuntimeAdmission.h"
#include "AIRuntime/RuntimeTypes.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <limits>

namespace Nexus::AIRuntime
{
struct FInstanceState;
struct FAdmissionReplayState;
inline constexpr std::size_t MaxAdmissionStreamCount = 64;
inline constexpr std::size_t NoAdmissionIndex = std::numeric_limits<std::size_t>::max();

struct FAdmissionPending
{
	AITransport::FOwnedRequest Request;
	FRuntimeRequestKey Key;
	std::uint64_t ReceiptOrdinal = 0;
	std::uint64_t IntakeOrdinal = 0;
	std::uint64_t IntakeTick = 0;
	std::uint64_t EffectiveTick = 0;
	std::optional<std::uint64_t> StageTick;
	std::size_t Trace = NoAdmissionIndex;
	std::size_t Replay = NoAdmissionIndex;
	bool bIntaken = false;
	EAdmissionBoundary IntakeBoundary = EAdmissionBoundary::BeforeStages;
};

struct FAdmissionStream
{
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	AITransport::FRequestCutoff Cutoff;
	AITransport::FRequestBinding Binding;
	std::uint64_t LastSequence = 0;
	std::uint64_t ReceiptOrdinal = 0;
	std::uint64_t IntakeOrdinal = 0;
	std::uint64_t TerminalOrdinal = 0;
	bool bAttached = false;
	bool bClosed = false;
};

struct FAdmissionTraceEntry
{
	FAdmissionTraceRecord Record;
	AITransport::FAdmissionCredit Credit;
	bool bOccupied = false;
	bool bFinalized = false;
};

struct FAdmissionIntent
{
	AITransport::FSnapshotLease Snapshot;
	AITransport::ERequestOutcome Outcome = AITransport::ERequestOutcome::Completed;
	std::uint32_t Schema = 0;
	std::size_t Bytes = 0;
	bool bValid = false;
};

struct FAdmissionControlEntry
{
	FAdmissionControlRecord Record;
	bool bValid = false;
};

struct FRuntimeAdmissionState
{
	FRuntimeAdmissionState() noexcept;
	~FRuntimeAdmissionState() noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeAdmissionConfig& Config, std::uint64_t Budget,
		std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeAdmissionConfig& Config) noexcept;
	[[nodiscard]] ERuntimeStatus Attach(AITransport::FRequestReader&& Reader, AITransport::FReplyWriter&& Writer, bool bReplay = false) noexcept;
	[[nodiscard]] ERuntimeStatus Detach(FInstanceState& Instance, std::uint64_t Source, std::uint64_t Tick, bool bRecordControl = true) noexcept;
	void CaptureAll(std::uint64_t Tick) noexcept;
	void BeginTick(FInstanceState& Instance, std::uint64_t Tick) noexcept;
	void EndTick(FInstanceState& Instance, std::uint64_t Tick) noexcept;
	void PrepareStage(std::uint64_t Stage, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus FinishStage(bool bSuccess, std::uint64_t Tick) noexcept;
	void CloseIngress() noexcept;
	[[nodiscard]] ERuntimeStatus DrainForStop(FInstanceState& Instance, std::uint64_t Tick, bool bRecordControl = true) noexcept;
	[[nodiscard]] std::span<const FRuntimeRequestView> Requests() const noexcept;
	[[nodiscard]] AITransport::ETransportStatus CloneInput(FRuntimeRequestKey Key, AITransport::FSnapshotLease& Out) const noexcept;
	[[nodiscard]] ERuntimeStatus Intent(FRuntimeRequestKey Key, std::uint32_t Schema, std::span<const std::byte> Bytes,
		AITransport::FSnapshotLease&& Snapshot, AITransport::ERequestOutcome Outcome) noexcept;
	[[nodiscard]] ERuntimeStatus Extract(std::uint64_t Source, FAdmissionTraceBuffers Buffers, FAdmissionTraceRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus ExtractControl(FAdmissionControlRecord& Out) noexcept;
	[[nodiscard]] ERuntimeStatus RecordBudget(std::uint32_t Budget, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus RecordWake(std::uint64_t Stage, std::uint64_t Tick) noexcept;
	[[nodiscard]] ERuntimeStatus RecordControl(FAdmissionControlRecord Record, std::size_t StreamIndex = NoAdmissionIndex) noexcept;
	void ReleaseClosed(std::size_t Index) noexcept;
	[[nodiscard]] ERuntimeStatus PrepareReplay(std::span<const FAdmissionReplayRecord> Records,
		std::span<const FAdmissionControlRecord> Controls) noexcept;
	void StartReplay(FInstanceState& Instance) noexcept;
	[[nodiscard]] bool ReplayRangeValid(std::uint64_t EndTick) const noexcept;
	[[nodiscard]] std::optional<std::uint64_t> ReplayStopTick() const noexcept;
	[[nodiscard]] bool ReplayStopsAt(std::uint64_t Tick) const noexcept;
	[[nodiscard]] FAdmissionObservation Observe() const noexcept;

	FRuntimeAdmissionConfig Config;
	RuntimeSupport::FBuffer<FAdmissionStream> Streams;
	RuntimeSupport::FBuffer<FAdmissionPending> Pending;
	RuntimeSupport::FBuffer<FAdmissionIntent> Intents;
	RuntimeSupport::FBuffer<std::byte> IntentBytes;
	RuntimeSupport::FBuffer<std::size_t> Ready;
	RuntimeSupport::FBuffer<FRuntimeRequestView> Views;
	RuntimeSupport::FBuffer<std::size_t> ViewPending;
	RuntimeSupport::FBuffer<FAdmissionTraceEntry> Trace;
	RuntimeSupport::FBuffer<std::byte> TraceBytes;
	RuntimeSupport::FBuffer<FAdmissionControlEntry> Controls;
	RuntimeSupport::TUnique<FAdmissionReplayState> Replay;
	FAdmissionObservation Observation;
	std::size_t ReadyCount = 0;
	std::size_t ViewCount = 0;
	std::uint64_t CapturedTick = 0;
	bool bCaptured = false;
	ERuntimeStatus IntentStatus = ERuntimeStatus::Ready;
	std::uint64_t ControlOrder = 0;
	std::uint64_t RecordedReplayRecords = 0;

private:
	[[nodiscard]] ERuntimeStatus Initialize(std::size_t Index, std::uint64_t Tick, EAdmissionBoundary Boundary) noexcept;
	[[nodiscard]] ERuntimeStatus Complete(std::size_t Index, std::uint64_t Tick, AITransport::ERequestOutcome Outcome,
		std::uint32_t Schema, std::span<const std::byte> Bytes, AITransport::FSnapshotLease&& Snapshot,
		EAdmissionBoundary Boundary) noexcept;
	void Intake(FInstanceState* Instance, std::size_t Stream, std::uint64_t Tick, bool bClosing, AITransport::ERequestOutcome Outcome,
		EAdmissionBoundary Boundary = EAdmissionBoundary::BeforeStages) noexcept;
	void ApplyControls(std::size_t Stream, std::uint64_t Tick) noexcept;
	[[nodiscard]] std::span<std::byte> TracePart(std::size_t Index, std::uint32_t Part) noexcept;
	[[nodiscard]] std::size_t FindRequest(FRuntimeRequestKey Key) const noexcept;
};
}
