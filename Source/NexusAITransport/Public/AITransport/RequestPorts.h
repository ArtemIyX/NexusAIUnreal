#pragma once
#include "AITransport/RequestTypes.h"
#include "AITransport/SnapshotStore.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::AITransport
{
namespace Tests
{
struct FRequestTestAccess;
}
struct FRequestState;
struct FRequestSlot;
class FRequestReader;
class FReplyWriter;
class FRequestChannel;
class NEXUSAITRANSPORT_API FAdmissionCredit final
{
	friend class FOwnedRequest;
	RuntimeSupport::TShared<FRequestState> State;

public:
	FAdmissionCredit() noexcept = default;
	~FAdmissionCredit() noexcept;
	FAdmissionCredit(FAdmissionCredit&& Other) noexcept;
	FAdmissionCredit& operator=(FAdmissionCredit&& Other) noexcept;
	[[nodiscard]] bool IsValid() const noexcept { return State.get() != nullptr; }
	void Reset() noexcept;
};

class NEXUSAITRANSPORT_API FOwnedRequest final
{
	friend class FRequestReader;
	friend class FReplyWriter;
	RuntimeSupport::TShared<FRequestState> State;
	FRequestTicket Ticket;
	FRequestSlot* Current() const noexcept;

public:
	FOwnedRequest() noexcept = default;
	~FOwnedRequest() noexcept;
	FOwnedRequest(FOwnedRequest&& Other) noexcept;
	FOwnedRequest& operator=(FOwnedRequest&& Other) noexcept;
	void Reset() noexcept;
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
	[[nodiscard]] std::span<const std::byte> GetPayload() const noexcept { return {Payload.data(), PayloadBytes}; }
};

class NEXUSAITRANSPORT_API FRequestProducer final : private Detail::MoveOnly
{
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;

public:
	FRequestProducer() noexcept = default;
	[[nodiscard]] ETransportStatus TryRequest(
		const FRequestSubmission& Submission, const FSnapshotLease* Snapshot, FRequestTicket& Out) noexcept;
	[[nodiscard]] ETransportStatus TryCancel(FRequestTicket Ticket) noexcept;
	// Cold freshness check with the producer role quiescent; any prior reservation counts as issued.
	[[nodiscard]] bool HasIssuedRequests() const noexcept;
	// Empty roles report closed. Observation does not replace TryRequest's publication check.
	[[nodiscard]] bool IsClosed() const noexcept;
	void RequestClose() noexcept;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
};

class NEXUSAITRANSPORT_API FReplyConsumer final : private Detail::MoveOnly
{
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;

public:
	FReplyConsumer() noexcept = default;
	[[nodiscard]] ETransportStatus TryReceive(FRequestReply& Out) noexcept;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
};

class NEXUSAITRANSPORT_API FRequestReader final : private Detail::MoveOnly
{
	friend class FRequestChannel;
	friend class FReplyWriter;
	RuntimeSupport::TShared<FRequestState> State;
	ETransportStatus Take(const FRequestCutoff& Cutoff, bool bCancel, FRequestTicket& Out) noexcept;

public:
	FRequestReader() noexcept = default;
	[[nodiscard]] ETransportStatus CaptureCutoff(FRequestCutoff& Out) const noexcept;
	[[nodiscard]] ETransportStatus TryTakeThrough(const FRequestCutoff& Cutoff, FOwnedRequest& Out) noexcept;
	[[nodiscard]] ETransportStatus TryTakeCancelThrough(const FRequestCutoff& Cutoff, FRequestCancel& Out) noexcept;
	[[nodiscard]] ETransportStatus AdmitCancel(const FRequestCancel& Cancel, std::uint64_t ControlTick) noexcept;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
};

class NEXUSAITRANSPORT_API FReplyWriter final : private Detail::MoveOnly
{
	friend class FRequestChannel;
	RuntimeSupport::TShared<FRequestState> State;

public:
	FReplyWriter() noexcept = default;
	[[nodiscard]] ETransportStatus Complete(FOwnedRequest&& Request, const FRequestCompletion& Completion,
		std::span<const std::byte> Payload, FSnapshotLease&& Response = {}) noexcept;
	// Serialized server owner only, after active request views have returned. Never waits for consumers.
	[[nodiscard]] ETransportStatus DrainAndClose(ERequestOutcome Outcome, std::uint64_t Tick) noexcept;
	void RequestClose() noexcept;
	[[nodiscard]] FRequestBinding GetBinding() const noexcept;
	[[nodiscard]] FRequestLimits GetLimits() const noexcept;
};

// Limits cap outstanding requests at 4096 and physical descriptor queues at 8192 slots.
// Prepare/reset/open require quiescent controls. The four flow roles retain storage independently.
class NEXUSAITRANSPORT_API FRequestChannel final
{
	friend struct Tests::FRequestTestAccess;
	friend struct FPairState;
	friend class FEndpointRegistry;
	RuntimeSupport::TShared<FRequestState> State;
	[[nodiscard]] ETransportStatus BindQuiescent(
		FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept;
	void ClearQuiescentLeases() noexcept;

public:
	FRequestChannel() noexcept = default;
	FRequestChannel(const FRequestChannel&) = delete;
	FRequestChannel& operator=(const FRequestChannel&) = delete;
	~FRequestChannel() noexcept;
	[[nodiscard]] static ETransportStatus Measure(const FRequestLimits& Limits, FChannelCapacity& Out) noexcept;
	[[nodiscard]] ETransportStatus Prepare(
		const FRequestLimits& Limits, FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept;
	[[nodiscard]] ETransportStatus OpenRoles(FRequestProducer& OutProducer, FReplyConsumer& OutReplies,
		FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept;
	void RequestClose() noexcept;
	[[nodiscard]] bool HasExternalReferences() const noexcept;
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept;
};
}
