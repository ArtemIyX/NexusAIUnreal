#pragma once

#include "AITransport/EndpointTypes.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

namespace Nexus::AITransport
{
using FWireChannel = TSpscChannel<FEnvelope, MaxInlinePayloadBytes>;

struct FPairState
{
	FEndpointHandle A;
	FEndpointHandle B;
	FWireChannel Forward;
	FWireChannel Reverse;
	std::size_t PayloadLimit = 0;

	void Close() noexcept { Forward.Close(); Reverse.Close(); }
	void ResetQuiescent() noexcept
	{
		static_cast<void>(Forward.ResetQuiescent());
		static_cast<void>(Reverse.ResetQuiescent());
		A = {};
		B = {};
	}
};

enum class EPairStorage : std::uint8_t
{
	Free,
	Active,
	Retired
};

struct FPairEntry
{
	RuntimeSupport::TShared<FPairState> Anchor;
	EPairStorage Status = EPairStorage::Free;
	std::uint64_t Generation = 0;
};

struct FEndpointRegistryState
{
	FEndpointRegistryConfig Config;
	RuntimeSupport::FBuffer<FEndpointHandle> Endpoints;
	RuntimeSupport::FBuffer<FPairEntry> Pairs;
	std::uint32_t ActivePairs = 0;
	bool bShutdown = false;
};
}
