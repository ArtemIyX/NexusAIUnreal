#include "Runtime/UnrealRuntimeBootstrap.h"
#include "UnrealRuntimeBootstrapState.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"

#include <utility>

namespace Nexus::AIRuntime
{
namespace
{
constexpr std::uint64_t BootstrapServiceId = 2;
constexpr std::uint64_t BootstrapUtilityId = 1;
constexpr std::uint64_t BootstrapSpatialId = 3;
constexpr std::uint64_t BootstrapNavigationId = 4;
constexpr std::uint64_t BootstrapRaysId = 5;
constexpr std::uint64_t BootstrapNavigationProvider = 1;
constexpr std::uint64_t BootstrapRaysProvider = 2;

struct FBootstrapFlow
{
	AITransport::FDuplexPort ClientData;
	AITransport::FDuplexPort ServerData;
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
};
bool BootstrapOpenFlow(AITransport::FEndpointRegistry& Registry, FRuntimeInstance& Instance, FRuntimeOwner Owner,
	AITransport::FEndpointHandle External, AITransport::FEndpointHandle Service, FBootstrapFlow& Out) noexcept
{
	AITransport::FPairHandle Pair;
	AITransport::FRequestReader Reader;
	AITransport::FReplyWriter Writer;
	return Registry.Connect(External, Service, Pair, Out.ClientData, Out.ServerData) == AITransport::ETransportStatus::Success
		&& Registry.OpenRequestRoles(Pair, External, Out.Requests, Out.Replies, Reader, Writer) == AITransport::ETransportStatus::Success
		&& Instance.AttachRequestServer(Owner, std::move(Reader), std::move(Writer)) == ERuntimeStatus::Ready;
}
ERuntimeStatus BootstrapBindProvider(FUnrealRuntimeBootstrapState& State, FBootstrapFlow& Flow,
	AITransport::FEndpointHandle Service, AITransport::FEndpointHandle External, std::uint64_t Id,
	std::uint64_t Capabilities, std::size_t Index, Spatial::FSpatialUnrealProviderLinkPorts& Out) noexcept
{
	auto Controller = RuntimeSupport::TryMakeShared<AITransport::FOwnedMessageLane>();
	if (!Controller) { return ERuntimeStatus::AllocationFailure; }
	const auto Prepared = Controller->Prepare(State.Config.ProviderLane, Service, External);
	if (Prepared != AITransport::ETransportStatus::Success)
	{
		return Prepared == AITransport::ETransportStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure
			: Prepared == AITransport::ETransportStatus::CapacityExceeded ? ERuntimeStatus::CapacityExceeded : ERuntimeStatus::InvalidConfiguration;
	}
	AITransport::FOwnedMessageProducer Producer;
	if (Controller->OpenRoles(Producer, Out.Consumer) != AITransport::ETransportStatus::Success) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Binding = Flow.Requests.GetBinding();
	Out.Descriptor = {Id, EProviderMode::ExternalAsync, Capabilities, EProviderUnits::Metres,
		{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation},
		static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest),
		static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult), 8};
	FSpatialProviderHandle Handle;
	const auto Attached = State.Instance->AttachSpatialQueryProvider(State.Owner, Out.Descriptor, std::move(Producer), Handle);
	if (Attached.Status != ERuntimeStatus::Ready) { return Attached.Status; }
	Out.Controller = Controller;
	State.Lanes[Index] = std::move(Controller);
	Out.Requests = std::move(Flow.Requests);
	Out.Replies = std::move(Flow.Replies);
	return ERuntimeStatus::Ready;
}
}

ERuntimeStatus FUnrealRuntimeBootstrap::Prepare(const FUnrealRuntimeBootstrapConfig& Config,
	FUnrealRuntimeClientHandles& OutClients, FUnrealRuntimeBridgePorts& OutBridge) noexcept
{
	if (State)
	{
		if (!State->bClosed) { return ERuntimeStatus::InvalidTransition; }
		if ((State->Clients.Utility && !State->Clients.Utility.IsUnique())
			|| (State->Clients.Spatial && (!State->Clients.Spatial.IsUnique() || State->Clients.Spatial->HasRetainedArtifacts()))
			|| (State->Host && !State->Host.IsUnique())) { return ERuntimeStatus::Busy; }
	}
	FUnrealRuntimeBootstrapCapacity Capacity;
	const auto Measured = Measure(Config, Capacity);
	if (Measured != ERuntimeStatus::Ready) { return Measured; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FUnrealRuntimeBootstrapState>();
	auto Registry = RuntimeSupport::TryMakeUnique<AITransport::FEndpointRegistry>();
	if (!Candidate || !Registry) { return ERuntimeStatus::AllocationFailure; }
	Candidate->Config = Config; Candidate->Capacity = Capacity;
	Candidate->Instance = RuntimeSupport::TryMakeShared<FRuntimeInstance>();
	Candidate->Host = RuntimeSupport::TryMakeShared<FUnrealRuntimeHost>();
	Candidate->Clients.Spatial = RuntimeSupport::TryMakeShared<FSpatialClientSession>();
	if (Config.Runtime.Utility.bEnabled) { Candidate->Clients.Utility = RuntimeSupport::TryMakeShared<Utility::FUtilityClientSession>(); }
	if (!Candidate->Instance || !Candidate->Host || !Candidate->Clients.Spatial
		|| (Config.Runtime.Utility.bEnabled && !Candidate->Clients.Utility)) { return ERuntimeStatus::AllocationFailure; }
	auto Status = Candidate->Instance->Prepare(Config.Runtime);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	const auto Transport = Registry->Prepare(Config.Transport);
	if (Transport != AITransport::ETransportStatus::Success)
	{
		return Transport == AITransport::ETransportStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration;
	}
	AITransport::FEndpointHandle Service, UtilityEndpoint, SpatialEndpoint, Navigation, Rays;
	if (Registry->RegisterEndpoint(BootstrapServiceId, Service) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(BootstrapUtilityId, UtilityEndpoint) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(BootstrapSpatialId, SpatialEndpoint) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(BootstrapNavigationId, Navigation) != AITransport::ETransportStatus::Success
		|| Registry->RegisterEndpoint(BootstrapRaysId, Rays) != AITransport::ETransportStatus::Success) { return ERuntimeStatus::InvalidConfiguration; }
	Status = Candidate->Instance->Start(Candidate->Owner);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	FBootstrapFlow UtilityFlow, SpatialFlow, NavigationFlow, RaysFlow;
	if (!BootstrapOpenFlow(*Registry, *Candidate->Instance, Candidate->Owner, UtilityEndpoint, Service, UtilityFlow)
		|| !BootstrapOpenFlow(*Registry, *Candidate->Instance, Candidate->Owner, SpatialEndpoint, Service, SpatialFlow)
		|| !BootstrapOpenFlow(*Registry, *Candidate->Instance, Candidate->Owner, Navigation, Service, NavigationFlow)
		|| !BootstrapOpenFlow(*Registry, *Candidate->Instance, Candidate->Owner, Rays, Service, RaysFlow)) { return ERuntimeStatus::AllocationFailure; }
	Status = Candidate->Instance->Pause(Candidate->Owner);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	FUnrealRuntimeBridgePorts Bridge;
	Status = BootstrapBindProvider(*Candidate, NavigationFlow, Service, Navigation, BootstrapNavigationProvider,
		Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection) | Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability), 0, Bridge.Ports.Navigation);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Status = BootstrapBindProvider(*Candidate, RaysFlow, Service, Rays, BootstrapRaysProvider,
		Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays), 1, Bridge.Ports.Rays);
	if (Status != ERuntimeStatus::Ready) { return Status; }
	if (Candidate->Instance->AcquireSpatialSourcePublisher(Candidate->Owner, Bridge.Sources) != ERuntimeStatus::Ready
		|| Candidate->Instance->AcquireSpatialExposurePublisher(Candidate->Owner, Bridge.Exposures) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialClientPorts SpatialPorts{std::move(SpatialFlow.Requests), std::move(SpatialFlow.Replies)};
	const auto SpatialPrepared = Candidate->Clients.Spatial->Prepare(Config.SpatialClient, std::move(SpatialPorts));
	if (SpatialPrepared.Status != ESpatialClientStatus::Ready)
	{
		return SpatialPrepared.Status == ESpatialClientStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration;
	}
	if (Candidate->Clients.Utility)
	{
		FUtilityRevisionPublisher Publisher;
		if (Candidate->Instance->AcquireUtilityPublisher(Candidate->Owner, Publisher) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
		Utility::FUtilityClientPorts UtilityPorts{std::move(UtilityFlow.Requests), std::move(UtilityFlow.Replies), std::move(UtilityFlow.ClientData.Send)};
		const auto UtilityPrepared = Candidate->Clients.Utility->Prepare(Config.UtilityClient, std::move(UtilityPorts), std::move(Publisher));
		if (UtilityPrepared.Status != Utility::EUtilityClientStatus::Ready)
		{
			return UtilityPrepared.Status == Utility::EUtilityClientStatus::AllocationFailure ? ERuntimeStatus::AllocationFailure : ERuntimeStatus::InvalidConfiguration;
		}
	}
	Status = Candidate->Instance->AdoptEndpointRegistry(Candidate->Owner, std::move(Registry));
	if (Status != ERuntimeStatus::Ready) { return Status; }
	Candidate->Clients.CoverProviders = {BootstrapNavigationProvider, BootstrapRaysProvider};
	Candidate->Clients.QueryProviders = {BootstrapNavigationProvider, BootstrapNavigationProvider, BootstrapRaysProvider};
	OutClients = Candidate->Clients;
	OutBridge = std::move(Bridge);
	State = std::move(Candidate);
	return ERuntimeStatus::Ready;
}
}
