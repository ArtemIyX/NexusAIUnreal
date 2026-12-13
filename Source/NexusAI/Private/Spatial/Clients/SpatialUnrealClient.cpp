#include "SpatialUnrealClientState.h"
#include "Engine/World.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial::UnrealClient
{
std::array<RuntimeSupport::TShared<FState>, ClientSlots> Registry;
namespace
{
std::uint64_t SpatialClientNextGeneration = 1;
}
RuntimeSupport::TShared<FState> Find(FSpatialUnrealClientHandle Handle) noexcept
{
	if (!IsInGameThread() || Handle.Slot >= Registry.size() || Handle.Generation == 0) { return {}; }
	auto State = Registry[Handle.Slot];
	return State && State->Generation == Handle.Generation ? State : RuntimeSupport::TShared<FState>{};
}
AITransport::FSnapshotConfig ResultStoreConfig() noexcept
{
	return {18, AIRuntime::SpatialQueryMaxResultBytes, 128, 512 * 1024};
}
namespace
{
bool ValidLink(const FSpatialUnrealProviderLinkPorts& Link, std::uint64_t Capabilities) noexcept
{
	const auto Binding = Link.Requests.GetBinding();
	const auto Limits = Link.Requests.GetLimits();
	const auto& Descriptor = Link.Descriptor;
	AITransport::FOwnedMessageLaneDescription Controller, Consumer;
	return Link.Controller && Link.Controller->Describe(Controller) == AITransport::ETransportStatus::Success
		&& Link.Consumer.Describe(Consumer) == AITransport::ETransportStatus::Success && Controller.LaneId == Consumer.LaneId
		&& Controller.Source == Binding.Responder && Controller.Destination == Binding.Requester
		&& Controller.QueueSlots == WorkSlots && Controller.MaxPayloadBytes >= AITransport::MaxOwnedMessageBytes
		&& Binding == Link.Replies.GetBinding() && !Link.Requests.IsClosed() && !Link.Requests.HasIssuedRequests()
		&& Descriptor.Id != 0 && Descriptor.Mode == AIRuntime::EProviderMode::ExternalAsync
		&& Descriptor.Peer == AIRuntime::FProviderPeerKey{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation}
		&& Descriptor.Capabilities == Capabilities && Descriptor.MaxInFlight == WorkSlots
		&& Descriptor.RequestSchema == RequestSchema && Descriptor.ResultSchema == ResultSchema
		&& Limits.MaxOutstanding >= 32 && Limits.MaxRequestBytes >= 4096 && Limits.MaxReplyBytes >= 4086
		&& Limits.MaxSnapshotBytes >= AIRuntime::SpatialQueryMaxResultBytes;
}
}
}

namespace Nexus::Spatial
{
using namespace UnrealClient;
ESpatialStatus MeasureSpatialUnrealClient(const FSpatialUnrealClientConfig& Config, FSpatialUnrealClientCapacity& Out) noexcept
{
	if (Config.WorldIdentity == 0) { return ESpatialStatus::InvalidInput; }
	AITransport::FChannelCapacity Store;
	if (AITransport::FSnapshotStore::Measure(ResultStoreConfig(), Store) != AITransport::ETransportStatus::Success)
	{
		return ESpatialStatus::Capacity;
	}
	FSpatialUnrealClientCapacity Candidate;
	Candidate.PreparedOwnedBytes = sizeof(RuntimeSupport::Detail::FSharedAllocation<FState>) + 2 * Store.ReservedBytes;
	Candidate.AllocationCount = 1 + 2 * Store.AllocationCount;
	Candidate.MaxExposureBytes = ExposureBudget;
	if (Candidate.PreparedOwnedBytes > Config.MaxOwnedBytes
		|| Candidate.MaxExposureBytes > Config.MaxOwnedBytes - Candidate.PreparedOwnedBytes) { return ESpatialStatus::Capacity; }
	Out = Candidate; return ESpatialStatus::Ready;
}
ESpatialStatus PrepareSpatialUnrealClient(UWorld& World, const FSpatialUnrealClientConfig& Config,
	FSpatialUnrealClientPorts&& Ports, AIRuntime::FSpatialSourcePublisher&& Sources,
	AIRuntime::FSpatialExposurePublisher&& Exposures, FSpatialUnrealClientHandle& Out) noexcept
{
	if (!IsInGameThread() || World.bIsTearingDown) { return ESpatialStatus::Unavailable; }
	FSpatialUnrealClientCapacity Capacity;
	const auto Measured = MeasureSpatialUnrealClient(Config, Capacity);
	if (Measured != ESpatialStatus::Ready) { return Measured; }
	if (!ValidLink(Ports.Navigation, ToMask(ESpatialProviderCapability::Projection)
			| ToMask(ESpatialProviderCapability::Reachability))
		|| !ValidLink(Ports.Rays, ToMask(ESpatialProviderCapability::SolidRays))
		|| Ports.Navigation.Descriptor.Id == Ports.Rays.Descriptor.Id
		|| Ports.Navigation.Requests.GetBinding() == Ports.Rays.Requests.GetBinding()) { return ESpatialStatus::InvalidInput; }
	std::size_t Index = 0;
	for (; Index < Registry.size() && Registry[Index]; ++Index) {}
	if (Index == Registry.size() || SpatialClientNextGeneration == UINT64_MAX) { return ESpatialStatus::Capacity; }
	auto Candidate = RuntimeSupport::TryMakeShared<FState>();
	if (!Candidate) { return ESpatialStatus::AllocationFailure; }
	for (FLink& Link : Candidate->Links)
	{
		if (Link.Results.Prepare(ResultStoreConfig()) != AITransport::ETransportStatus::Success) { return ESpatialStatus::AllocationFailure; }
	}
	Candidate->Config = Config; Candidate->World = &World; Candidate->OwnedBytes = Capacity.PreparedOwnedBytes;
	for (const auto* Link : {&Ports.Navigation, &Ports.Rays})
	{
		Candidate->LaneBytes += Link->Controller->GetRetainedStorageBytes();
		AITransport::FChannelCapacity Flow;
		static_cast<void>(AITransport::FRequestChannel::Measure(Link->Requests.GetLimits(), Flow));
		Candidate->FlowBytes += Flow.ReservedBytes;
	}
	Candidate->Links[0].Ports = std::move(Ports.Navigation); Candidate->Links[1].Ports = std::move(Ports.Rays);
	Candidate->Sources = std::move(Sources); Candidate->Exposures = std::move(Exposures);
	Candidate->Generation = SpatialClientNextGeneration++;
	Registry[Index] = Candidate;
	EnsureDelegates();
	RefreshNative(*Candidate);
	Out = {Candidate->Generation, static_cast<std::uint32_t>(Index)};
	return ESpatialStatus::Ready;
}
ESpatialStatus PumpSpatialUnrealNativeIO(FSpatialUnrealClientHandle Client, std::uint64_t CurrentRuntimeTick,
	FSpatialUnrealClientProgress& Out) noexcept
{
	auto State = Find(Client);
	if (!State) { return ESpatialStatus::Unavailable; }
	if (State->bInPump || State->NativeDepth != 0) { return ESpatialStatus::Busy; }
	State->bInPump = true;
	State->Tick = (std::max)(State->Tick, CurrentRuntimeTick);
	FSpatialUnrealClientProgress Progress;
	if (!State->bClosing)
	{
		RefreshNative(*State);
		if (!State->bClosing)
		{
			PumpTransport(*State, Progress);
			RunNavigation(*State);
			PollPhysics(*State, Progress);
		}
	}
	Progress.RuntimeTick = State->Tick; Progress.OwnedBytes = State->OwnedBytes + State->ExposureBytes;
	Progress.LaneBytes = State->LaneBytes; Progress.RetainedFlowBytes = State->FlowBytes;
	Progress.Navigation = State->NavStatus; Progress.Physics = State->PhysicsStatus; Progress.bClosing = State->bClosing;
	for (const FLink& Link : State->Links)
	{
		for (const FWork& Work : Link.Work) { if (Work.Phase != EWorkPhase::Free) { ++Progress.Pending; } }
	}
	State->bInPump = false;
	Out = Progress;
	return State->bClosing ? ESpatialStatus::Cancelled : ESpatialStatus::Ready;
}
}
