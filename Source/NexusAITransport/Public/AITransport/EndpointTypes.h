#pragma once

#include "AITransport/SpscChannel.h"
#include "AITransport/SnapshotTypes.h"
#include "AITransport/RequestLimits.h"

namespace Nexus::AITransport
{
struct FEndpointHandle
{
	std::uint64_t Registry = 0;
	std::uint64_t Id = 0;
	std::uint64_t Generation = 0;
	bool operator==(const FEndpointHandle&) const = default;
};

struct FPairHandle
{
	std::uint64_t Registry = 0;
	std::uint64_t Generation = 0;
	std::uint32_t Slot = 0;
	bool operator==(const FPairHandle&) const = default;
};

struct FEnvelope
{
	FEndpointHandle Source;
	FEndpointHandle Destination;
	std::uint32_t Schema = 0;
};

inline constexpr std::size_t MaxInlinePayloadBytes = 4096;
using FWireMessage = TMessage<FEnvelope, MaxInlinePayloadBytes>;

struct FEndpointRegistryConfig
{
	std::uint32_t MaxEndpoints = 32;
	std::uint32_t MaxActivePairs = 16;
	std::uint32_t PairStorageSlots = 32;
	FChannelConfig Channel;
	std::size_t MaxReservedBytes = 256 * 1024 * 1024;
	bool bEnableSnapshots = false;
	FSnapshotConfig Snapshots;
	bool bEnableRequests = false;
	FRequestLimits Requests;
};
}
