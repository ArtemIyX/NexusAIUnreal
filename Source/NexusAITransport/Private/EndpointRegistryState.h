#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/SnapshotStore.h"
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
	FSnapshotStore ForwardSnapshots;
	FSnapshotStore ReverseSnapshots;

	[[nodiscard]] bool HasExternalSnapshots() const noexcept
	{
		return ForwardSnapshots.HasExternalReferences() || ReverseSnapshots.HasExternalReferences();
	}
	void Close() noexcept
	{
		Forward.Close();
		Reverse.Close();
		ForwardSnapshots.Close();
		ReverseSnapshots.Close();
	}
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept
	{
		if (HasExternalSnapshots())
		{
			return ETransportStatus::Busy;
		}
		const ETransportStatus First = ForwardSnapshots.ResetQuiescent();
		if (First != ETransportStatus::Success && First != ETransportStatus::NotPrepared)
		{
			return First;
		}
		const ETransportStatus Second = ReverseSnapshots.ResetQuiescent();
		if (Second != ETransportStatus::Success && Second != ETransportStatus::NotPrepared)
		{
			return Second;
		}
		static_cast<void>(Forward.ResetQuiescent());
		static_cast<void>(Reverse.ResetQuiescent());
		A = {};
		B = {};
		return ETransportStatus::Success;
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
