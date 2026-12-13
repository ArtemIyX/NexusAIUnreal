#pragma once

#include "AITransport/EndpointTypes.h"
#include "AITransport/SnapshotStore.h"
#include "AITransport/RequestPorts.h"
#include "NexusRuntimeSupport/FallibleOwner.h"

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
	std::size_t PayloadLimit = 0;
	FSnapshotStore ForwardSnapshots;
	FSnapshotStore ReverseSnapshots;
	FRequestChannel ForwardRequests;
	FRequestChannel ReverseRequests;
	bool bRequestsEnabled = false;
	std::uint32_t QueueSlots = 0;

	[[nodiscard]] bool HasExternalSnapshots() noexcept
	{
		if (ForwardRequests.HasExternalReferences() || ReverseRequests.HasExternalReferences())
		{
			return true;
		}
		// Ledger leases belong to this retired pair; drop them before testing child-pool uniqueness.
		ForwardRequests.ClearQuiescentLeases();
		ReverseRequests.ClearQuiescentLeases();
		return ForwardSnapshots.HasExternalReferences() || ReverseSnapshots.HasExternalReferences();
	}
	void Close() noexcept
	{
		Forward.Close();
		Reverse.Close();
		ForwardRequests.RequestClose();
		ReverseRequests.RequestClose();
		ForwardSnapshots.Close();
		ReverseSnapshots.Close();
	}
	[[nodiscard]] ETransportStatus ResetQuiescent() noexcept
	{
		if (HasExternalSnapshots())
		{
			return ETransportStatus::Busy;
		}
		if (bRequestsEnabled)
		{
			const auto ForwardRequest = ForwardRequests.ResetQuiescent();
			const auto ReverseRequest = ReverseRequests.ResetQuiescent();
			if (ForwardRequest != ETransportStatus::Success || ReverseRequest != ETransportStatus::Success)
			{
				return ForwardRequest != ETransportStatus::Success ? ForwardRequest : ReverseRequest;
			}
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
		Handle = {};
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
	FChannelCapacity Capacity;
	RuntimeSupport::FBuffer<FEndpointHandle> Endpoints;
	RuntimeSupport::FBuffer<FPairEntry> Pairs;
	std::uint32_t ActivePairs = 0;
	bool bShutdown = false;
};
}
