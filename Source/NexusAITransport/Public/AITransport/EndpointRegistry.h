#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/RequestPorts.h"
#include "AITransport/SnapshotStore.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::AITransport
{
namespace Tests
{
struct FEndpointTestAccess;
}
struct FPairState;
struct FPairEntry;
struct FEndpointRegistryState;
class FEndpointRegistry;
using PairRef = RuntimeSupport::TShared<FPairState>;

struct FProducerPortDescription
{
	FPairHandle Pair;
	FEndpointHandle Source;
	FEndpointHandle Destination;
	Size PayloadLimit = 0;
	bool bSnapshotsEnabled = false;
	FSnapshotConfig Snapshots;
	U32 QueueSlots = 0;
};

// Each port owns one execution role. Moves and destruction require that role's operations to have returned.
// A port retains pair storage independently of the registry. Closing alone does not permit reclamation.
// Concurrent readers may acquire snapshots through a stable port. Queue operations and publishing remain single-owner.
class NEXUSAITRANSPORT_API FProducerPort : private Detail::MoveOnly
{
	friend class FEndpointRegistry;
	friend struct Tests::FChannelTestAccess;
	PairRef State;
	bool bForward = true;
	FProducerPort(PairRef InState, bool bInForward) noexcept;

public:
	FProducerPort() noexcept = default;
	// Succeeds for retained closed ports and reports only immutable identity and capacity.
	[[nodiscard]] Status Describe(FProducerPortDescription& Out) const noexcept;
	[[nodiscard]] Status TrySend(U32 Schema, ByteView Payload) noexcept;
	[[nodiscard]] Status TryPublishSnapshot(U32 Schema, U64 Revision, ByteView Bytes) noexcept;
	[[nodiscard]] Status TryAcquirePublishedSnapshot(FSnapshotLease& Out) const noexcept;
};

class NEXUSAITRANSPORT_API FConsumerPort : private Detail::MoveOnly
{
	friend class FEndpointRegistry;
	PairRef State;
	bool bForward = true;
	FConsumerPort(PairRef InState, bool bInForward) noexcept;

public:
	FConsumerPort() noexcept = default;
	[[nodiscard]] Status TryReceive(FWireMessage& Out) noexcept;
	[[nodiscard]] Status TryAcquireSnapshot(FSnapshotLease& Out) const noexcept;
};

struct FDuplexPort
{
	FProducerPort Send;
	FConsumerPort Receive;
};

struct FEndpointRegistryDescription
{
	U64 Identity = 0;
	FEndpointRegistryConfig Config;
	FChannelCapacity Capacity;
	bool bShutdown = false;
};

// The caller serializes control operations. Port operations may run concurrently.
// Reuse requires all old ports and child snapshot leases to be released. Once the registry's anchor is unique,
// no new references can appear, and the final release makes completed role writes visible to the control owner.
// Prepare holds the old and candidate pools until it succeeds. Success invalidates prior handles.
class NEXUSAITRANSPORT_API FEndpointRegistry final
{
	friend struct Tests::FEndpointTestAccess;
	RuntimeSupport::TUnique<FEndpointRegistryState> State;
	const U64 Identity;
	U64 EndpointEpoch = 0;
	U64 PairEpoch = 0;
	[[nodiscard]] bool IsCurrent(FEndpointHandle Handle) const noexcept;
	FPairEntry* Find(FPairHandle Handle) noexcept;
	Status Ready() const noexcept;

public:
	FEndpointRegistry() noexcept;
	~FEndpointRegistry() noexcept;
	FEndpointRegistry(const FEndpointRegistry&) = delete;
	FEndpointRegistry& operator=(const FEndpointRegistry&) = delete;
	[[nodiscard]] static Status Measure(const FEndpointRegistryConfig& Config, FChannelCapacity& Out) noexcept;
	// Zero endpoint and pair capacities are valid. Failure preserves the current registry.
	[[nodiscard]] Status Prepare(const FEndpointRegistryConfig& Config) noexcept;
	// Succeeds after shutdown. Failure on an unprepared registry leaves Out unchanged.
	[[nodiscard]] Status Describe(FEndpointRegistryDescription& Out) const noexcept;
	[[nodiscard]] Status ValidateOwnedRequestBindings(std::span<const FRequestBinding> ServerBindings) const noexcept;
	[[nodiscard]] Status RegisterEndpoint(U64 Id, FEndpointHandle& Out) noexcept;
	[[nodiscard]] Status Connect(FEndpointHandle EndpointA, FEndpointHandle EndpointB, FPairHandle& OutPair,
		FDuplexPort& OutA, FDuplexPort& OutB) noexcept;
	[[nodiscard]] Status OpenRequestRoles(FPairHandle Handle, FEndpointHandle Requester, FRequestProducer& OutProducer,
		FReplyConsumer& OutReplies, FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept;
	[[nodiscard]] Status DisconnectEndpoint(FEndpointHandle Handle) noexcept;
	[[nodiscard]] Status DisconnectPair(FPairHandle Handle) noexcept;
	[[nodiscard]] U32 ReclaimRetired() noexcept;
	void Shutdown() noexcept;
};
}
