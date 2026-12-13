#include "Runtime/UnrealRuntimeBootstrap.h"
#include "UnrealRuntimeBootstrapState.h"
#include "UnrealRuntimeRunnable.h"

namespace Nexus::AIRuntime
{
ERuntimeStatus FUnrealRuntimeBootstrap::Measure(const FUnrealRuntimeBootstrapConfig& Config,
	FUnrealRuntimeBootstrapCapacity& Out) noexcept
{
	const auto& Runtime = Config.Runtime;
	const auto& Transport = Config.Transport;
	const auto& Requests = Transport.Requests;
	if (!Runtime.Spatial.bEnabled || !Runtime.Spatial.Queries.bEnabled || Runtime.Spatial.Queries.MaxQueries == 0
		|| Runtime.Admission.MaxStreams < 4 || Runtime.Admission.MaxPendingPerStream < 32
		|| Runtime.Admission.MaxRequestBytes < 4096 || Runtime.Admission.MaxReplyBytes < 4096
		|| Runtime.Admission.MaxSnapshotBytes < 262144
		|| Transport.MaxEndpoints < 5 || Transport.MaxActivePairs < 4 || Transport.PairStorageSlots < 4
		|| !Transport.bEnableSnapshots || !Transport.bEnableRequests || Transport.Channel.MaxPayloadBytes < 4096
		|| Transport.Channel.Slots < 32 || Requests.RequestQueueSlots < 32 || Requests.CancelQueueSlots < 32
		|| Transport.Snapshots.MaxBytes < 262144 || Requests.MaxOutstanding < 32
		|| Requests.MaxRequestBytes < 4096 || Requests.MaxReplyBytes < 4096 || Requests.MaxSnapshotBytes < 262144
		|| Requests.TraceRecords > Runtime.Admission.TraceRecordsPerStream
		|| Requests.InputSnapshotClones != Runtime.Admission.MaxSnapshotClonesPerRequest
		|| Config.ProviderLane.QueueSlots != 8 || Config.ProviderLane.MaxPayloadBytes != SpatialQueryMaxRequestBytes
		|| Runtime.Spatial.LogicalCreditsPerLink != 8 || Runtime.Spatial.MaxProviderLinks < 2
		|| Runtime.Spatial.Providers.MaxBindings < 2 || Runtime.Spatial.Providers.MaxTicketsPerBinding < 8
		|| Config.SpatialClient.MaxTiles > Runtime.Spatial.MaxTiles
		|| Config.SpatialClient.MaxQueries > Runtime.Spatial.Queries.MaxQueries
		|| (Runtime.Utility.bEnabled && Config.UtilityClient.MaxAgents > Runtime.MaxAgents)) { return ERuntimeStatus::InvalidConfiguration; }
	FUnrealRuntimeBootstrapCapacity Capacity;
	auto Status = FRuntimeInstance::Measure(Runtime, Capacity.Runtime);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	const auto RegistryStatus = AITransport::FEndpointRegistry::Measure(Transport, Capacity.Registry);
	if (RegistryStatus != AITransport::ETransportStatus::Success)
	{
		return RegistryStatus == AITransport::ETransportStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	AITransport::FChannelCapacity Lane;
	if (AITransport::FOwnedMessageLane::Measure(Config.ProviderLane, Lane) != AITransport::ETransportStatus::Success) { return ERuntimeStatus::InvalidConfiguration; }
	if (Lane.ReservedBytes > Runtime.Spatial.Queries.MaxRetainedPortBytes / 2) { return ERuntimeStatus::CapacityExceeded; }
	if (Runtime.Utility.bEnabled)
	{
		const auto Measured = Utility::FUtilityClientSession::Measure(Config.UtilityClient, Capacity.UtilityOwnedBytes);
		if (Measured.Status != Utility::EUtilityClientStatus::Ready)
		{
			return Measured.Status == Utility::EUtilityClientStatus::Full ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
		}
		if (Config.UtilityClient.MaxPending > Requests.MaxOutstanding) { return ERuntimeStatus::InvalidConfiguration; }
	}
	FSpatialClientCapacity Client;
	const auto SpatialMeasured = FSpatialClientSession::Measure(Config.SpatialClient, Requests, Client);
	if (SpatialMeasured.Status != ESpatialClientStatus::Ready)
	{
		return SpatialMeasured.Status == ESpatialClientStatus::Full ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	Capacity.SpatialOwnedBytes = Client.OwnedBytes;
	Spatial::FSpatialUnrealClientCapacity Bridge;
	if (Spatial::MeasureSpatialUnrealClient({1, Config.BridgeReservedBytes}, Bridge) != Spatial::ESpatialStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	Capacity.BridgeReservedBytes = Config.BridgeReservedBytes;
	Capacity.LaneBytes = 2 * Lane.ReservedBytes;
	Capacity.ControllerBytes = sizeof(FUnrealRuntimeBootstrapState) + sizeof(AITransport::FEndpointRegistry)
		+ RuntimeSupport::SharedAllocationSize<FRuntimeInstance>()
		+ RuntimeSupport::SharedAllocationSize<FUnrealRuntimeHost>()
		+ RuntimeSupport::SharedAllocationSize<FUnrealRuntimeRunState>() + sizeof(FUnrealRuntimeRunnable)
		+ 2 * RuntimeSupport::SharedAllocationSize<AITransport::FOwnedMessageLane>()
		+ RuntimeSupport::SharedAllocationSize<FSpatialClientSession>() - sizeof(FSpatialClientSession);
	if (Runtime.Utility.bEnabled)
	{
		Capacity.ControllerBytes += RuntimeSupport::SharedAllocationSize<Utility::FUtilityClientSession>() - sizeof(Utility::FUtilityClientSession);
	}
	const auto Limit = Config.MaxReservedBytes;
	std::uint64_t Total = 0;
	for (const auto Bytes : {Capacity.Runtime.ReservedBytes, std::uint64_t(Capacity.Registry.ReservedBytes),
		Capacity.UtilityOwnedBytes, Capacity.SpatialOwnedBytes, Capacity.LaneBytes, Capacity.ControllerBytes, Capacity.BridgeReservedBytes})
	{
		if (Bytes > Limit - Total) { return ERuntimeStatus::CapacityExceeded; }
		Total += Bytes;
	}
	const auto RegistryBytes = Capacity.Registry.ReservedBytes + sizeof(AITransport::FEndpointRegistry);
	if (Capacity.Runtime.ReservedBytes > Runtime.MaxReservedBytes
		|| RegistryBytes > Runtime.MaxReservedBytes - Capacity.Runtime.ReservedBytes) { return ERuntimeStatus::CapacityExceeded; }
	Capacity.ReservedBytes = Total;
	Out = Capacity;
	return ERuntimeStatus::Ready;
}
}
