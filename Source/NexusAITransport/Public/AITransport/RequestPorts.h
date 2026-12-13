#pragma once

#include "AITransport/RequestTypes.h"
#include "AITransport/SnapshotStore.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::AITransport
{
struct FRequestState;
namespace Tests { struct FRequestTestAccess; }
class FRequestChannel;
class FRequestReader;
class FReplyWriter;

class NEXUSAITRANSPORT_API FAdmissionCredit final
{
public:
	FAdmissionCredit() noexcept = default;
	~FAdmissionCredit() noexcept;
	FAdmissionCredit(FAdmissionCredit&& Other) noexcept;
	FAdmissionCredit& operator=(FAdmissionCredit&& Other) noexcept;
	FAdmissionCredit(const FAdmissionCredit&) = delete;
	FAdmissionCredit& operator=(const FAdmissionCredit&) = delete;
	[[nodiscard]] bool IsValid() const noexcept { return static_cast<bool>(State); }
	void Reset() noexcept;
private:
	friend class FOwnedRequest;
	RuntimeSupport::TShared<FRequestState> State;
};

class NEXUSAITRANSPORT_API FOwnedRequest final
{
public:
	FOwnedRequest() noexcept = default;
	~FOwnedRequest() noexcept;
	FOwnedRequest(FOwnedRequest&& Other) noexcept;
	FOwnedRequest& operator=(FOwnedRequest&& Other) noexcept;
	FOwnedRequest(const FOwnedRequest&) = delete;
	FOwnedRequest& operator=(const FOwnedRequest&) = delete;
	[[nodiscard]] bool IsValid() const noexcept;
	[[nodiscard]] FRequestMetadata GetMetadata() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetPayload() const noexcept;
	[[nodiscard]] bool HasSnapshot() const noexcept;
	[[nodiscard]] ETransportStatus GetSnapshotView(FRequestSnapshotView& Out) const noexcept;
	[[nodiscard]] FSnapshotKey GetSnapshotKey() const noexcept;
	[[nodiscard]] std::uint32_t GetSnapshotSchema() const noexcept;
	[[nodiscard]] std::span<const std::byte> GetSnapshotBytes() const noexcept;
	[[nodiscard]] std::uint32_t GetSnapshotCloneBudget() const noexcept;
	// Serialized server owner only. Moves one pre-reserved lease; releases do not replenish this budget.
	[[nodiscard]] ETransportStatus CloneSnapshot(FSnapshotLease& Out) const noexcept;
	[[nodiscard]] std::optional<std::uint64_t> GetCancelAdmissionTick() const noexcept;
	[[nodiscard]] FAdmissionCredit TakeAdmissionCredit() noexcept;
	void Reset() noexcept;
private:
	friend class FRequestReader;
	friend class FReplyWriter;
	RuntimeSupport::TShared<FRequestState> State;
	FRequestTicket Ticket;
};

struct FRequestCutoff
{
	[[nodiscard]] bool IsClosed() const noexcept { return bClosed; }
private:
	friend class FRequestReader;
	friend struct Tests::FRequestTestAccess;
	FChannelCutoff Requests;
	FChannelCutoff Cancels;
	std::uint64_t Flow = 0;
	bool bClosed = false;
};

struct FRequestReply
{
	FRequestMetadata Metadata;
	FRequestCompletion Completion;
	std::uint32_t PayloadBytes = 0;
	std::array<std::byte, MaxInlinePayloadBytes> Payload{};
	FSnapshotLease Snapshot;
	[[nodiscard]] std::span<const std::byte> GetPayload() const noexcept { return std::span{Payload}.first(PayloadBytes); }
};

class NEXUSAITRANSPORT_API FRequestProducer final
{
public:
	FRequestProducer() noexcept = default;
	FRequestProducer(FRequestProducer&&) noexcept = default;
	FRequestProducer& operator=(FRequestProducer&&) noexcept = default;
	FRequestProducer(const FRequestProducer&) = delete;
	FRequestProducer& operator=(const FRequestProducer&) = delete;
	[[nodiscard]] ETransportStatus TryRequest(const FRequestSubmission& Submission,
		const FSnapshotLease* Snapshot, FRequestTicket& Out) noexcept;
	[[nodiscard]] ETransportStatus TryCancel(FRequestTicket Ticket) noexcept;
	// Cold freshness check with the producer role quiescent; any prior reservation counts as issued.
	[[nodiscard]] bool HasIssuedRequests() const noexcept;
	// Empty roles report closed. Observation does not replace TryRequest's publication check.
	[[nodiscard]] bool IsClosed() const noexcept;
	void RequestClose() noexcept;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
private:
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;
};

class NEXUSAITRANSPORT_API FReplyConsumer final
{
public:
	FReplyConsumer() noexcept = default;
	FReplyConsumer(FReplyConsumer&&) noexcept = default;
	FReplyConsumer& operator=(FReplyConsumer&&) noexcept = default;
	FReplyConsumer(const FReplyConsumer&) = delete;
	FReplyConsumer& operator=(const FReplyConsumer&) = delete;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
	[[nodiscard]] ETransportStatus TryReceive(FRequestReply& Out) noexcept;
private:
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;
};

class NEXUSAITRANSPORT_API FRequestReader final
{
public:
	FRequestReader() noexcept = default;
	FRequestReader(FRequestReader&&) noexcept = default;
	FRequestReader& operator=(FRequestReader&&) noexcept = default;
	FRequestReader(const FRequestReader&) = delete;
	FRequestReader& operator=(const FRequestReader&) = delete;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
	[[nodiscard]] ETransportStatus CaptureCutoff(FRequestCutoff& Out) const noexcept;
	[[nodiscard]] ETransportStatus TryTakeThrough(const FRequestCutoff& Cutoff, FOwnedRequest& Out) noexcept;
	[[nodiscard]] ETransportStatus TryTakeCancelThrough(const FRequestCutoff& Cutoff, FRequestCancel& Out) noexcept;
	[[nodiscard]] ETransportStatus AdmitCancel(const FRequestCancel& Cancel, std::uint64_t ControlTick) noexcept;
private:
	friend class FRequestChannel;
	friend class FReplyWriter;
	RuntimeSupport::TShared<FRequestState> State;
};

class NEXUSAITRANSPORT_API FReplyWriter final
{
public:
	FReplyWriter() noexcept = default;
	FReplyWriter(FReplyWriter&&) noexcept = default;
	FReplyWriter& operator=(FReplyWriter&&) noexcept = default;
	FReplyWriter(const FReplyWriter&) = delete;
	FReplyWriter& operator=(const FReplyWriter&) = delete;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
	[[nodiscard]] ETransportStatus Complete(FOwnedRequest&& Request, const FRequestCompletion& Completion,
		std::span<const std::byte> Payload, FSnapshotLease&& Response = {}) noexcept;
	// Serialized server owner only, after active request views have returned. Never waits for consumers.
	[[nodiscard]] ETransportStatus DrainAndClose(ERequestOutcome Outcome, std::uint64_t Tick) noexcept;
	void RequestClose() noexcept;
private:
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;
};

// Limits cap outstanding requests at 4096 and physical descriptor queues at 8192 slots.
// Prepare/reset/open require quiescent controls. The four flow roles retain storage independently.
class NEXUSAITRANSPORT_API FRequestChannel final
{
public:
	FRequestChannel() noexcept = default;
	~FRequestChannel() noexcept;
	FRequestChannel(const FRequestChannel&) = delete;
	FRequestChannel& operator=(const FRequestChannel&) = delete;
	[[nodiscard]] static ETransportStatus Measure(const FRequestLimits& Limits, FChannelCapacity& Out) noexcept;
	[[nodiscard]] ETransportStatus Prepare(const FRequestLimits& Limits, FPairHandle Pair,
		FEndpointHandle Requester, FEndpointHandle Responder) noexcept;
	[[nodiscard]] ETransportStatus OpenRoles(FRequestProducer& OutProducer, FReplyConsumer& OutReplies,
		FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept;
	void RequestClose() noexcept;
	[[nodiscard]] bool HasExternalReferences() const noexcept;
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept;
private:
	friend struct Tests::FRequestTestAccess;
	friend struct FPairState;
	friend class FEndpointRegistry;
	[[nodiscard]] ETransportStatus BindQuiescent(FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept;
	void ClearQuiescentLeases() noexcept;
	RuntimeSupport::TShared<FRequestState> State;
};
}
