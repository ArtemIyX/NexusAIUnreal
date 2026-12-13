#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/SnapshotStore.h"
#include "AITransport/RequestPorts.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::AITransport
{
struct FPairState;
struct FEndpointRegistryState;
namespace Tests { struct FEndpointTestAccess; }
class FEndpointRegistry;

struct FProducerPortDescription
{
	FPairHandle Pair;
	FEndpointHandle Source;
	FEndpointHandle Destination;
	std::size_t PayloadLimit = 0;
	bool bSnapshotsEnabled = false;
	FSnapshotConfig Snapshots;
	std::uint32_t QueueSlots = 0;
};

// Each port owns one execution role. Moves/destruction require that role's operations to have returned.
// A port retains portable pair storage independently of registry lifetime; Close alone is not a reclamation proof.
// Snapshot acquire methods permit concurrent readers of a stable port; queue roles and snapshot publication remain single-owner.
class NEXUSAITRANSPORT_API FProducerPort
{
public:
	FProducerPort() noexcept = default;
	FProducerPort(FProducerPort&&) noexcept = default;
	FProducerPort& operator=(FProducerPort&&) noexcept = default;
	FProducerPort(const FProducerPort&) = delete;
	FProducerPort& operator=(const FProducerPort&) = delete;
	// Immutable identity/capacity only; succeeds for retained closed ports and does not imply fresh queues.
	[[nodiscard]] ETransportStatus Describe(FProducerPortDescription& Out) const noexcept;
	[[nodiscard]] ETransportStatus TrySend(std::uint32_t Schema, std::span<const std::byte> Payload) noexcept;
	[[nodiscard]] ETransportStatus TryPublishSnapshot(std::uint32_t Schema, std::uint64_t Revision, std::span<const std::byte> Bytes) noexcept;
	[[nodiscard]] ETransportStatus TryAcquirePublishedSnapshot(FSnapshotLease& Out) const noexcept;

private:
	friend class FEndpointRegistry;
	friend struct Tests::FChannelTestAccess;
	FProducerPort(RuntimeSupport::TShared<FPairState> InState, bool bInForward) noexcept;
	RuntimeSupport::TShared<FPairState> State;
	bool bForward = true;
};

class NEXUSAITRANSPORT_API FConsumerPort
{
public:
	FConsumerPort() noexcept = default;
	FConsumerPort(FConsumerPort&&) noexcept = default;
	FConsumerPort& operator=(FConsumerPort&&) noexcept = default;
	FConsumerPort(const FConsumerPort&) = delete;
	FConsumerPort& operator=(const FConsumerPort&) = delete;
	[[nodiscard]] ETransportStatus TryReceive(FWireMessage& Out) noexcept;
	[[nodiscard]] ETransportStatus TryAcquireSnapshot(FSnapshotLease& Out) const noexcept;

private:
	friend class FEndpointRegistry;
	FConsumerPort(RuntimeSupport::TShared<FPairState> InState, bool bInForward) noexcept;
	RuntimeSupport::TShared<FPairState> State;
	bool bForward = true;
};

struct FDuplexPort
{
	FProducerPort Send;
	FConsumerPort Receive;
};

struct FEndpointRegistryDescription
{
	std::uint64_t Identity = 0;
	FEndpointRegistryConfig Config;
	FChannelCapacity Capacity;
	bool bShutdown = false;
};

// Controls are serialized by their caller, without thread-ID binding. Port calls may run concurrently.
// No new references can appear after an anchor becomes unique: only this control owner mints ports and no weak/raw handles escape.
// Acquire uniqueness observes completed role writes after acq_rel final release, permitting allocation-free slot reuse.
// Prepare/reclamation require all old ports and child snapshot leases released. The temporary preparation peak
// contains both prior and candidate pools; disabled snapshots add fixed metadata but no snapshot state/byte allocations.
// Zero endpoint/pair capacities are valid. Successful preparation replaces configuration and invalidates prior handles.
class NEXUSAITRANSPORT_API FEndpointRegistry final
{
public:
	FEndpointRegistry() noexcept;
	~FEndpointRegistry() noexcept;
	FEndpointRegistry(const FEndpointRegistry&) = delete;
	FEndpointRegistry& operator=(const FEndpointRegistry&) = delete;
	FEndpointRegistry(FEndpointRegistry&&) = delete;
	FEndpointRegistry& operator=(FEndpointRegistry&&) = delete;

	[[nodiscard]] static ETransportStatus Measure(const FEndpointRegistryConfig& Config, FChannelCapacity& Out) noexcept;
	[[nodiscard]] ETransportStatus Prepare(const FEndpointRegistryConfig& Config) noexcept;
	// Describe succeeds after shutdown and reports bShutdown; unprepared failure preserves Out.
	[[nodiscard]] ETransportStatus Describe(FEndpointRegistryDescription& Out) const noexcept;
	[[nodiscard]] ETransportStatus ValidateOwnedRequestBindings(std::span<const FRequestBinding> ServerBindings) const noexcept;
	[[nodiscard]] ETransportStatus RegisterEndpoint(std::uint64_t StableId, FEndpointHandle& Out) noexcept;
	[[nodiscard]] ETransportStatus Connect(FEndpointHandle A, FEndpointHandle B, FPairHandle& OutPair,
		FDuplexPort& OutA, FDuplexPort& OutB) noexcept;
	[[nodiscard]] ETransportStatus OpenRequestRoles(FPairHandle Pair, FEndpointHandle Requester,
		FRequestProducer& OutProducer, FReplyConsumer& OutReplies, FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept;
	[[nodiscard]] ETransportStatus DisconnectEndpoint(FEndpointHandle Endpoint) noexcept;
	[[nodiscard]] ETransportStatus DisconnectPair(FPairHandle Pair) noexcept;
	[[nodiscard]] std::uint32_t ReclaimRetired() noexcept;
	void Shutdown() noexcept;

private:
	friend struct Tests::FEndpointTestAccess;
	[[nodiscard]] bool IsCurrent(FEndpointHandle Endpoint) const noexcept;
	RuntimeSupport::TUnique<FEndpointRegistryState> State;
	const std::uint64_t Identity;
	std::uint64_t EndpointEpoch = 0;
	std::uint64_t PairEpoch = 0;
};
}
