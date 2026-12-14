#pragma once
#include "AITransport/TransportApi.h"
#include "AITransport/EndpointTypes.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
namespace Nexus::AITransport
{
inline constexpr Size MaxOwnedMessageBytes = 32768;
using FOwnedMessage = TMessage<FEnvelope, MaxOwnedMessageBytes>;
struct FOwnedMessageLaneConfig
{
	U32 QueueSlots = 64, MaxPayloadBytes = MaxOwnedMessageBytes;
	U64 MaxReservedBytes = 1 << 24;
};
class FOwnedMessageLaneId
{
	friend class FOwnedMessageLane;
	U64 Value = 0;

public:
	FOwnedMessageLaneId() noexcept = default;
	[[nodiscard]] bool IsValid() const noexcept { return Value != 0; }
	bool operator==(const FOwnedMessageLaneId&) const = default;
};
struct FOwnedMessageLaneDescription
{
	FEndpointHandle Source, Destination;
	U32 QueueSlots = 0, MaxPayloadBytes = 0;
	Size RetainedStorageBytes = 0;
	FOwnedMessageLaneId LaneId;
};
struct FOwnedMessageLaneState;
using LaneRef = RuntimeSupport::TShared<FOwnedMessageLaneState>;
// One serialized producer role. Moving or destroying this role requires quiescence.
class NEXUSAITRANSPORT_API FOwnedMessageProducer final : private Detail::MoveOnly
{
	friend class FOwnedMessageLane;
	LaneRef State;
	bool bHasPublished = false;

public:
	FOwnedMessageProducer() noexcept = default;
	[[nodiscard]] Status TrySend(U32 Schema, ByteView Payload) noexcept;
	// Read publication history only while this producer role is quiescent.
	[[nodiscard]] bool HasPublished() const noexcept { return bHasPublished && State; }
	// Empty roles report closed. TrySend still checks whether publication can proceed.
	[[nodiscard]] bool IsClosed() const noexcept;
	[[nodiscard]] Status Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] Size GetRetainedStorageBytes() const noexcept;
};

// Copies complete values without borrowing queue storage. Accepted values drain before Closed.
class NEXUSAITRANSPORT_API FOwnedMessageConsumer final : private Detail::MoveOnly
{
	friend class FOwnedMessageLane;
	LaneRef State;

public:
	FOwnedMessageConsumer() noexcept = default;
	[[nodiscard]] Status TryReceive(FOwnedMessage& Out) noexcept;
	[[nodiscard]] Status Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] Size GetRetainedStorageBytes() const noexcept;
};

// Explicit caller wiring. Endpoint values imply no registry membership or routing.
// Serialize cold controls. Close may overlap producer/consumer operations.
// Destroying the controller closes retained roles. Final storage release has no thread affinity.
class NEXUSAITRANSPORT_API FOwnedMessageLane final
{
	LaneRef State;
	bool bRolesOpened = false;

public:
	FOwnedMessageLane() noexcept = default;
	~FOwnedMessageLane() noexcept;
	FOwnedMessageLane(const FOwnedMessageLane&) = delete;
	FOwnedMessageLane& operator=(const FOwnedMessageLane&) = delete;
	[[nodiscard]] static Status Measure(const FOwnedMessageLaneConfig& Config, FChannelCapacity& Out) noexcept;
	// Reprepare requires prior roles to be released. Failed preparation preserves the old lane.
	[[nodiscard]] Status Prepare(
		const FOwnedMessageLaneConfig& Config, FEndpointHandle Source, FEndpointHandle Destination) noexcept;
	// Opens roles once per preparation. Both outputs must be empty and quiescent and failure preserves them.
	[[nodiscard]] Status OpenRoles(FOwnedMessageProducer& OutProducer, FOwnedMessageConsumer& OutConsumer) noexcept;
	// Describes immutable capacity and binding even when the roles have sent data or closed.
	[[nodiscard]] Status Describe(FOwnedMessageLaneDescription& Out) const noexcept;
	[[nodiscard]] Size GetRetainedStorageBytes() const noexcept;
	void Close() noexcept;
};
}
