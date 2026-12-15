#pragma once

#include "AITransport/EndpointRegistry.h"

namespace Nexus::AITransport
{
using FWireChannel = TSpscChannel<FEnvelope, MaxInlinePayloadBytes>;

struct FPairState
{
	FPairHandle Handle;
	FEndpointHandle A;
	FEndpointHandle B;
	FWireChannel Forward;
	FWireChannel Reverse;
	Size PayloadLimit = 0;
	FSnapshotStore ForwardSnapshots;
	FSnapshotStore ReverseSnapshots;
	FRequestChannel ForwardRequests;
	FRequestChannel ReverseRequests;
	bool bRequestsEnabled = false;
	U32 QueueSlots = 0;

	FWireChannel& Messages(bool bForward) noexcept { return bForward ? Forward : Reverse; }
	FSnapshotStore& Snapshots(bool bForward) noexcept { return bForward ? ForwardSnapshots : ReverseSnapshots; }
	FRequestChannel& Requests(bool bForward) noexcept { return bForward ? ForwardRequests : ReverseRequests; }
	FEndpointHandle Endpoint(bool bForward) const noexcept { return bForward ? A : B; }
	bool Includes(FEndpointHandle HandleToMatch) const noexcept { return A == HandleToMatch || B == HandleToMatch; }
	[[nodiscard]] bool HasExternalSnapshots() noexcept;
	void Close() noexcept;
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept;
	ETransportStatus Setup(const FEndpointRegistryConfig& Config, FPairHandle Seed) noexcept;
};

enum class EPairStorage : std::uint8_t
{
	Free,
	Active,
	Retired
};

struct FPairEntry
{
	PairRef Anchor;
	EPairStorage Status = EPairStorage::Free;
	U64 Generation = 0;

	bool HasExternalReferences() const noexcept { return !Anchor.IsUnique() || Anchor->HasExternalSnapshots(); }
};

struct FEndpointRegistryState
{
	FEndpointRegistryConfig Config;
	FChannelCapacity Capacity;
	RuntimeSupport::FBuffer<FEndpointHandle> Endpoints;
	RuntimeSupport::FBuffer<FPairEntry> Pairs;
	U32 ActivePairs = 0;
	bool bShutdown = false;

	void Retire(FPairEntry& Entry) noexcept;
	Status Collect(U32& Count) noexcept;
};
}
