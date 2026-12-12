#pragma once

#include "RuntimeAdmissionState.h"

namespace Nexus::AIRuntime
{
struct FAdmissionReplayEntry
{
	FAdmissionTraceRecord Record;
	AITransport::FSnapshotStore SnapshotStore;
	AITransport::FSnapshotLease Snapshot;
	AITransport::FRequestTicket Ticket;
	std::size_t Stream = 0;
	bool bSubmitted = false;
	bool bCancelSent = false;
	bool bCompleted = false;
};

struct FAdmissionReplayStream
{
	AITransport::FRequestChannel Channel;
	AITransport::FRequestProducer Producer;
	AITransport::FReplyConsumer Replies;
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	FRuntimeRequestKey Source;
	std::uint64_t TerminalOrdinal = 0;
	bool bAttached = false;
};

struct FAdmissionReplayState
{
	[[nodiscard]] static AITransport::FRequestLimits Limits(const FRuntimeAdmissionConfig& Config) noexcept;
	[[nodiscard]] static ERuntimeStatus Measure(const FRuntimeAdmissionConfig& Config, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(const FRuntimeAdmissionConfig& Config, std::span<const FAdmissionReplayRecord> Records,
		std::span<const FAdmissionControlRecord> Controls) noexcept;
	void Inject(FRuntimeAdmissionState& Admission, FInstanceState& Instance, std::uint64_t Tick) noexcept;
	void InjectRequests(FRuntimeAdmissionState& Admission, std::uint64_t Tick, EAdmissionBoundary Phase,
		std::uint64_t Source = 0, std::uint64_t Generation = 0, std::uint64_t Connection = 0) noexcept;
	void AfterTick(FRuntimeAdmissionState& Admission, std::uint64_t Tick) noexcept;
	void Verify(FRuntimeAdmissionState& Admission, std::uint64_t Tick) noexcept;
	void VerifyCompletion(FRuntimeAdmissionState& Admission, const FAdmissionPending& Pending,
		const FAdmissionTraceRecord& Actual) noexcept;
	[[nodiscard]] ERuntimeStatus PrepareStream(FRuntimeRequestKey Source, std::uint32_t CloneBudget,
		std::uint32_t ReplyCapacity, std::uint32_t SnapshotCapacity, std::size_t& Out) noexcept;
	[[nodiscard]] bool AttachStream(FRuntimeAdmissionState& Admission, std::size_t Index) noexcept;
	[[nodiscard]] std::size_t Find(AITransport::FRequestTicket Ticket) const noexcept;
	[[nodiscard]] std::span<const std::byte> Part(std::size_t Record, std::uint32_t Part) const noexcept;

	FRuntimeAdmissionConfig Config;
	RuntimeSupport::FBuffer<FAdmissionReplayEntry> Entries;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	RuntimeSupport::FBuffer<FAdmissionReplayStream> Streams;
	RuntimeSupport::FBuffer<FAdmissionControlRecord> Controls;
	std::size_t StreamCount = 0;
	std::size_t RecordCount = 0;
	std::optional<std::uint64_t> StopTick;
	std::optional<std::uint64_t> LastAfterTick;
};
}
