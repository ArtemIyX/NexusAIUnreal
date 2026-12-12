#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/TransportApi.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

#include <span>

namespace Nexus::AITransport
{
struct FPairState;
struct FEndpointRegistryState;
namespace Tests { struct FEndpointTestAccess; }
class FEndpointRegistry;

// Each port owns one execution role. Moves/destruction require that role's operations to have returned.
// A port retains portable pair storage independently of registry lifetime; Close alone is not a reclamation proof.
class NEXUSAITRANSPORT_API FProducerPort
{
public:
	FProducerPort() noexcept = default;
	FProducerPort(FProducerPort&&) noexcept = default;
	FProducerPort& operator=(FProducerPort&&) noexcept = default;
	FProducerPort(const FProducerPort&) = delete;
	FProducerPort& operator=(const FProducerPort&) = delete;
	[[nodiscard]] ETransportStatus TrySend(std::uint32_t Schema, std::span<const std::byte> Payload) noexcept;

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

// Controls are serialized by their caller, without thread-ID binding. Port calls may run concurrently.
// No new references can appear after an anchor becomes unique: only this control owner mints ports and no weak/raw handles escape.
// Acquire uniqueness observes completed role writes after acq_rel final release, permitting allocation-free slot reuse.
// Prepare additionally requires all old ports released; its temporary peak contains both the prior and candidate pools.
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
	[[nodiscard]] ETransportStatus RegisterEndpoint(std::uint64_t StableId, FEndpointHandle& Out) noexcept;
	[[nodiscard]] ETransportStatus Connect(FEndpointHandle A, FEndpointHandle B, FPairHandle& OutPair,
		FDuplexPort& OutA, FDuplexPort& OutB) noexcept;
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
