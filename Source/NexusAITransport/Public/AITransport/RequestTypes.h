#pragma once

#include "AITransport/EndpointTypes.h"
#include <optional>
#include <span>
#include "AITransport/RequestLimits.h"

namespace Nexus::AITransport
{
struct FRequestBinding
{
	FPairHandle Pair;
	FEndpointHandle Requester;
	FEndpointHandle Responder;
	std::uint64_t Flow = 0;
	bool operator==(const FRequestBinding&) const = default;
};
struct FRequestTicket
{
	FPairHandle Pair;
	FEndpointHandle Requester;
	std::uint64_t Flow = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FRequestTicket&) const = default;
};
struct FRequestSubmission
{
	std::uint64_t Sequence = 0;
	std::uint64_t TargetTick = 0;
	std::uint64_t Route = 0;
	std::uint32_t Schema = 0;
	std::span<const std::byte> Payload;
};
struct FRequestMetadata
{
	FRequestTicket Ticket;
	std::uint64_t Sequence = 0;
	std::uint64_t TargetTick = 0;
	std::uint64_t Route = 0;
	std::uint32_t Schema = 0;
};
struct FRequestSnapshotView
{
	bool bPresent = false;
	FSnapshotKey Key;
	std::uint32_t Schema = 0;
	std::span<const std::byte> Bytes;
};
struct FRequestCancel
{
	FRequestTicket Ticket;
};
enum class ERequestOutcome : std::uint8_t
{
	Completed, Cancelled, Disconnected, Stopped, RejectedLate, RejectedFuture,
	RejectedSequence, UnknownRoute, HandlerFailed, Expired
};
struct FRequestCompletion
{
	std::uint64_t IntakeTick = 0;
	std::optional<std::uint64_t> StageAdmissionTick;
	std::uint64_t CompletionTick = 0;
	ERequestOutcome Outcome = ERequestOutcome::Completed;
	std::uint32_t Schema = 0;
};
}
