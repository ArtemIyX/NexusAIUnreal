#pragma once

#include "AITransport/RequestLimits.h"
#include "AITransport/SnapshotTypes.h"

namespace Nexus::AITransport
{
struct FEndpointHandle
{
	U64 Registry = 0;
	U64 Id = 0;
	U64 Generation = 0;
	bool operator==(const FEndpointHandle&) const = default;
};

struct FPairHandle
{
	U64 Registry = 0;
	U64 Generation = 0;
	U32 Slot = 0;
	bool operator==(const FPairHandle&) const = default;
};

struct FEnvelope
{
	FEndpointHandle Source;
	FEndpointHandle Destination;
	U32 Schema = 0;
};

inline constexpr Size MaxInlinePayloadBytes = 4096;
using FWireMessage = TMessage<FEnvelope, MaxInlinePayloadBytes>;

struct FEndpointRegistryConfig
{
	U32 MaxEndpoints = 32;
	U32 MaxActivePairs = 16;
	U32 PairStorageSlots = 32;
	FChannelConfig Channel;
	Size MaxReservedBytes = 1 << 28;
	bool bEnableSnapshots = false;
	FSnapshotConfig Snapshots;
	bool bEnableRequests = false;
	FRequestLimits Requests;
};
}
