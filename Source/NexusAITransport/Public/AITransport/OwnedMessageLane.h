#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::AITransport
{
inline constexpr std::size_t MaxOwnedMessageBytes = 32768;
using FOwnedMessage = TMessage<FEnvelope, MaxOwnedMessageBytes>;

struct FOwnedMessageLaneConfig
{
	std::uint32_t QueueSlots = 64;
	std::uint32_t MaxPayloadBytes = MaxOwnedMessageBytes;
	std::uint64_t MaxReservedBytes = 16ULL * 1024 * 1024;
};

class FOwnedMessageLaneId
{
public:
	FOwnedMessageLaneId() noexcept = default;
	[[nodiscard]] bool IsValid() const noexcept { return Value != 0; }
	bool operator==(const FOwnedMessageLaneId&) const = default;
private:
	friend class FOwnedMessageLane;
	std::uint64_t Value = 0;
};

struct FOwnedMessageLaneDescription
{
	FEndpointHandle Source;
	FEndpointHandle Destination;
	std::uint32_t QueueSlots = 0;
	std::uint32_t MaxPayloadBytes = 0;
	std::size_t RetainedStorageBytes = 0;
	FOwnedMessageLaneId LaneId;
};

struct FOwnedMessageLaneState;

// One serialized producer role. Moving/destruction requires this role quiescent.
class NEXUSAITRANSPORT_API FOwnedMessageProducer final
{
public:
	FOwnedMessageProducer() noexcept = default;
	FOwnedMessageProducer(FOwnedMessageProducer&&) noexcept = default;
	FOwnedMessageProducer& operator=(FOwnedMessageProducer&&) noexcept = default;
	FOwnedMessageProducer(const FOwnedMessageProducer&) = delete;
	FOwnedMessageProducer& operator=(const FOwnedMessageProducer&) = delete;

	[[nodiscard]] ETransportStatus TrySend(std::uint32_t Schema, std::span<const std::byte> Payload) noexcept;
	// Query publication history only while this producer role is quiescent.
	[[nodiscard]] bool HasPublished() const noexcept { return State && bHasPublished; }
	// Empty roles report closed. Close observation does not replace TrySend's publication check.
	[[nodiscard]] bool IsClosed() const noexcept;
	[[nodiscard]] ETransportStatus Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] std::size_t GetRetainedStorageBytes() const noexcept;
private:
	friend class FOwnedMessageLane;
	RuntimeSupport::TShared<FOwnedMessageLaneState> State;
	bool bHasPublished = false;
};

// Copies complete values; no queue storage is borrowed. Accepted values drain before Closed.
class NEXUSAITRANSPORT_API FOwnedMessageConsumer final
{
public:
	FOwnedMessageConsumer() noexcept = default;
	FOwnedMessageConsumer(FOwnedMessageConsumer&&) noexcept = default;
	FOwnedMessageConsumer& operator=(FOwnedMessageConsumer&&) noexcept = default;
	FOwnedMessageConsumer(const FOwnedMessageConsumer&) = delete;
	FOwnedMessageConsumer& operator=(const FOwnedMessageConsumer&) = delete;

	[[nodiscard]] ETransportStatus TryReceive(FOwnedMessage& Out) noexcept;
	[[nodiscard]] ETransportStatus Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] std::size_t GetRetainedStorageBytes() const noexcept;
private:
	friend class FOwnedMessageLane;
	RuntimeSupport::TShared<FOwnedMessageLaneState> State;
};

// Explicit caller wiring; endpoint values imply no registry membership or routing.
// Cold controls require serialization. Close may overlap producer/consumer operations.
// Controller destruction closes retained roles; final storage release has no thread affinity.
class NEXUSAITRANSPORT_API FOwnedMessageLane final
{
public:
	FOwnedMessageLane() noexcept = default;
	~FOwnedMessageLane() noexcept;
	FOwnedMessageLane(const FOwnedMessageLane&) = delete;
	FOwnedMessageLane& operator=(const FOwnedMessageLane&) = delete;
	FOwnedMessageLane(FOwnedMessageLane&&) = delete;
	FOwnedMessageLane& operator=(FOwnedMessageLane&&) = delete;

	[[nodiscard]] static ETransportStatus Measure(const FOwnedMessageLaneConfig& Config, FChannelCapacity& Out) noexcept;
	// Reprepare requires all prior roles released. Failed preparation preserves the old lane.
	[[nodiscard]] ETransportStatus Prepare(const FOwnedMessageLaneConfig& Config, FEndpointHandle Source, FEndpointHandle Destination) noexcept;
	// Once per preparation; output roles must be empty and quiescent. Failure preserves both.
	[[nodiscard]] ETransportStatus OpenRoles(FOwnedMessageProducer& OutProducer, FOwnedMessageConsumer& OutConsumer) noexcept;
	// Immutable capacity/binding only; does not certify fresh, unsent or open roles.
	[[nodiscard]] ETransportStatus Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] std::size_t GetRetainedStorageBytes() const noexcept;
	void Close() noexcept;
private:
	RuntimeSupport::TShared<FOwnedMessageLaneState> State;
	bool bRolesOpened = false;
};
}
