#include "AITransport/EndpointRegistry.h"
#include "EndpointRegistryState.h"
#include "RequestState.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::AITransport
{
namespace
{
std::atomic_uint64_t NextRegistryIdentity{1};

[[nodiscard]] std::uint64_t AcquireIdentity() noexcept
{
	std::uint64_t Candidate = NextRegistryIdentity.load(std::memory_order_relaxed);
	while (Candidate != std::numeric_limits<std::uint64_t>::max())
	{
		if (NextRegistryIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

[[nodiscard]] ETransportStatus Reclaim(FEndpointRegistryState& State, std::uint32_t& Count) noexcept
{
	ETransportStatus FirstFailure = ETransportStatus::Success;
	for (std::size_t Index = 0; Index < State.Pairs.size(); ++Index)
	{
		FPairEntry& Pair = State.Pairs[Index];
		if (Pair.Status != EPairStorage::Retired || !Pair.Anchor.IsUnique() || Pair.Anchor->HasExternalSnapshots())
		{
			continue;
		}
		const ETransportStatus Reset = Pair.Anchor->ResetQuiescent();
		if (Reset != ETransportStatus::Success)
		{
			if (FirstFailure == ETransportStatus::Success)
			{
				FirstFailure = Reset;
			}
			continue;
		}
		if (State.bShutdown)
		{
			Pair.Anchor->Close();
		}
		Pair.Status = EPairStorage::Free;
		++Count;
	}
	return FirstFailure;
}

void Retire(FEndpointRegistryState& State, FPairEntry& Pair) noexcept
{
	Pair.Anchor->Close();
	Pair.Status = EPairStorage::Retired;
	--State.ActivePairs;
}
}

FProducerPort::FProducerPort(RuntimeSupport::TShared<FPairState> InState, bool bInForward) noexcept
	: State(std::move(InState)), bForward(bInForward) {}
FConsumerPort::FConsumerPort(RuntimeSupport::TShared<FPairState> InState, bool bInForward) noexcept
	: State(std::move(InState)), bForward(bInForward) {}

ETransportStatus FProducerPort::Describe(FProducerPortDescription& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	FProducerPortDescription Description;
	Description.Pair = State->Handle;
	Description.Source = bForward ? State->A : State->B;
	Description.Destination = bForward ? State->B : State->A;
	Description.PayloadLimit = State->PayloadLimit;
	Description.QueueSlots = State->QueueSlots;
	Description.bSnapshotsEnabled = (bForward ? State->ForwardSnapshots : State->ReverseSnapshots)
		.Describe(Description.Snapshots) == ETransportStatus::Success;
	Out = Description;
	return ETransportStatus::Success;
}

ETransportStatus FProducerPort::TrySend(std::uint32_t Schema, std::span<const std::byte> Payload) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Schema == 0 || Payload.size() > State->PayloadLimit)
	{
		return ETransportStatus::InvalidPayload;
	}
	FWireMessage Message;
	Message.Header = {bForward ? State->A : State->B, bForward ? State->B : State->A, Schema};
	Message.PayloadBytes = static_cast<std::uint32_t>(Payload.size());
	if (!Payload.empty())
	{
		std::copy(Payload.begin(), Payload.end(), Message.Payload.begin());
	}
	return (bForward ? State->Forward : State->Reverse).TryPush(Message);
}

ETransportStatus FProducerPort::TryPublishSnapshot(std::uint32_t Schema, std::uint64_t Revision, std::span<const std::byte> Bytes) noexcept
{
	return State ? (bForward ? State->ForwardSnapshots : State->ReverseSnapshots).TryPublish(Schema, Revision, Bytes)
		: ETransportStatus::NotPrepared;
}

ETransportStatus FProducerPort::TryAcquirePublishedSnapshot(FSnapshotLease& Out) const noexcept
{
	return State ? (bForward ? State->ForwardSnapshots : State->ReverseSnapshots).TryAcquireLatest(Out)
		: ETransportStatus::NotPrepared;
}

ETransportStatus FConsumerPort::TryAcquireSnapshot(FSnapshotLease& Out) const noexcept
{
	return State ? (bForward ? State->ForwardSnapshots : State->ReverseSnapshots).TryAcquireLatest(Out)
		: ETransportStatus::NotPrepared;
}

ETransportStatus FConsumerPort::TryReceive(FWireMessage& Out) noexcept
{
	return State ? (bForward ? State->Forward : State->Reverse).TryPop(Out) : ETransportStatus::NotPrepared;
}

FEndpointRegistry::FEndpointRegistry() noexcept : Identity(AcquireIdentity()) {}
FEndpointRegistry::~FEndpointRegistry() noexcept { Shutdown(); }

ETransportStatus FEndpointRegistry::Measure(const FEndpointRegistryConfig& Config, FChannelCapacity& Out) noexcept
{
	if (Config.MaxActivePairs > Config.PairStorageSlots)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	FChannelCapacity Channel;
	const ETransportStatus Valid = FWireChannel::Measure(Config.Channel, Channel);
	if (Valid != ETransportStatus::Success)
	{
		return Valid;
	}
	if (Config.MaxEndpoints > RuntimeSupport::FBuffer<FEndpointHandle>::max_size()
		|| Config.PairStorageSlots > RuntimeSupport::FBuffer<FPairEntry>::max_size())
	{
		return ETransportStatus::CapacityExceeded;
	}
	const std::size_t Budget = (std::min)(Config.MaxReservedBytes, static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	std::size_t Total = sizeof(FEndpointRegistryState);
	if (Total > Budget)
	{
		return ETransportStatus::CapacityExceeded;
	}
	auto Add = [&Total, Budget](std::size_t Count, std::size_t Size)
	{
		if (Size != 0 && Count > (Budget - Total) / Size)
		{
			return false;
		}
		Total += Count * Size;
		return true;
	};
	if (!Add(Config.MaxEndpoints, sizeof(FEndpointHandle)) || !Add(Config.PairStorageSlots, sizeof(FPairEntry))
		|| !Add(Config.PairStorageSlots, RuntimeSupport::SharedAllocationSize<FPairState>())
		|| !Add(Config.PairStorageSlots, Channel.ReservedBytes) || !Add(Config.PairStorageSlots, Channel.ReservedBytes))
	{
		return ETransportStatus::CapacityExceeded;
	}
	std::size_t Allocations = 1 + (Config.MaxEndpoints != 0 ? 1 : 0) + (Config.PairStorageSlots != 0 ? 1 : 0)
		+ static_cast<std::size_t>(Config.PairStorageSlots) * 3;
	if (Config.bEnableSnapshots)
	{
		FChannelCapacity Snapshots;
		const ETransportStatus SnapshotValid = FSnapshotStore::Measure(Config.Snapshots, Snapshots);
		if (SnapshotValid != ETransportStatus::Success)
		{
			return SnapshotValid;
		}
		if (!Add(Config.PairStorageSlots, Snapshots.ReservedBytes) || !Add(Config.PairStorageSlots, Snapshots.ReservedBytes))
		{
			return ETransportStatus::CapacityExceeded;
		}
		Allocations += static_cast<std::size_t>(Config.PairStorageSlots) * 2 * Snapshots.AllocationCount;
	}
	if (Config.bEnableRequests)
	{
		FChannelCapacity Requests;
		const ETransportStatus RequestValid = FRequestChannel::Measure(Config.Requests, Requests);
		if (RequestValid != ETransportStatus::Success)
		{
			return RequestValid;
		}
		if (!Add(Config.PairStorageSlots, Requests.ReservedBytes) || !Add(Config.PairStorageSlots, Requests.ReservedBytes))
		{
			return ETransportStatus::CapacityExceeded;
		}
		Allocations += static_cast<std::size_t>(Config.PairStorageSlots) * 2 * Requests.AllocationCount;
	}
	Out = {Total, Allocations};
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::Prepare(const FEndpointRegistryConfig& Config) noexcept
{
	if (State)
	{
		for (std::size_t Index = 0; Index < State->Pairs.size(); ++Index)
		{
			if (!State->Pairs[Index].Anchor.IsUnique() || State->Pairs[Index].Anchor->HasExternalSnapshots())
			{
				return ETransportStatus::Busy;
			}
		}
	}
	if (Identity == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	FChannelCapacity Capacity;
	const ETransportStatus Valid = Measure(Config, Capacity);
	if (Valid != ETransportStatus::Success)
	{
		return Valid;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FEndpointRegistryState>();
	if (!Candidate || (Config.MaxEndpoints != 0 && !Candidate->Endpoints.TryResize(Config.MaxEndpoints))
		|| (Config.PairStorageSlots != 0 && !Candidate->Pairs.TryResize(Config.PairStorageSlots)))
	{
		return ETransportStatus::AllocationFailure;
	}
	Candidate->Config = Config;
	Candidate->Capacity = Capacity;
	for (std::size_t Index = 0; Index < Candidate->Pairs.size(); ++Index)
	{
		auto Pair = RuntimeSupport::TryMakeShared<FPairState>();
		if (!Pair)
		{
			return ETransportStatus::AllocationFailure;
		}
		Pair->PayloadLimit = Config.Channel.MaxPayloadBytes;
		const ETransportStatus Forward = Pair->Forward.Prepare(Config.Channel);
		if (Forward != ETransportStatus::Success)
		{
			return Forward;
		}
		const ETransportStatus Reverse = Pair->Reverse.Prepare(Config.Channel);
		if (Reverse != ETransportStatus::Success)
		{
			return Reverse;
		}
		Pair->QueueSlots = Config.Channel.Slots;
		if (Config.bEnableSnapshots)
		{
			const ETransportStatus FirstSnapshot = Pair->ForwardSnapshots.Prepare(Config.Snapshots);
			if (FirstSnapshot != ETransportStatus::Success)
			{
				return FirstSnapshot;
			}
			const ETransportStatus SecondSnapshot = Pair->ReverseSnapshots.Prepare(Config.Snapshots);
			if (SecondSnapshot != ETransportStatus::Success)
			{
				return SecondSnapshot;
			}
		}
		if (Config.bEnableRequests)
		{
			const FPairHandle PlaceholderPair{Identity, 1, static_cast<std::uint32_t>(Index)};
			const FEndpointHandle PlaceholderA{Identity, 1, 1};
			const FEndpointHandle PlaceholderB{Identity, 2, 1};
			const auto ForwardRequests = Pair->ForwardRequests.Prepare(Config.Requests, PlaceholderPair, PlaceholderA, PlaceholderB);
			if (ForwardRequests != ETransportStatus::Success)
			{
				return ForwardRequests;
			}
			const auto ReverseRequests = Pair->ReverseRequests.Prepare(Config.Requests, PlaceholderPair, PlaceholderB, PlaceholderA);
			if (ReverseRequests != ETransportStatus::Success)
			{
				return ReverseRequests;
			}
			Pair->bRequestsEnabled = true;
		}
		Candidate->Pairs[Index].Anchor = std::move(Pair);
	}
	State.swap(Candidate);
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::Describe(FEndpointRegistryDescription& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	Out = {Identity, State->Config, State->Capacity, State->bShutdown};
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::ValidateOwnedRequestBindings(std::span<const FRequestBinding> ServerBindings) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (State->bShutdown)
	{
		return ETransportStatus::Closed;
	}
	for (const FPairEntry& Pair : State->Pairs)
	{
		for (const FRequestChannel* Channel : {&Pair.Anchor->ForwardRequests, &Pair.Anchor->ReverseRequests})
		{
			if (!Channel->State || !Channel->State->bRolesOpened
				|| Channel->State->bServerClosed.load(std::memory_order_acquire))
			{
				continue;
			}
			const FRequestBinding Binding = Channel->State->Binding;
			bool bFound = false;
			for (const FRequestBinding& Server : ServerBindings)
			{
				if (Server.Pair.Registry == Identity && Server == Binding)
				{
					bFound = true;
					break;
				}
			}
			if (!bFound)
			{
				return ETransportStatus::InvalidConfiguration;
			}
		}
	}
	return ETransportStatus::Success;
}

bool FEndpointRegistry::IsCurrent(FEndpointHandle Endpoint) const noexcept
{
	if (!State || Endpoint.Registry != Identity || Endpoint.Id == 0 || Endpoint.Generation == 0)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < State->Endpoints.size(); ++Index)
	{
		if (State->Endpoints[Index] == Endpoint)
		{
			return true;
		}
	}
	return false;
}

ETransportStatus FEndpointRegistry::RegisterEndpoint(std::uint64_t StableId, FEndpointHandle& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (State->bShutdown)
	{
		return ETransportStatus::Closed;
	}
	if (StableId == 0)
	{
		return ETransportStatus::InvalidPayload;
	}
	std::size_t Free = State->Endpoints.size();
	for (std::size_t Index = 0; Index < State->Endpoints.size(); ++Index)
	{
		if (State->Endpoints[Index].Id == StableId)
		{
			return ETransportStatus::DuplicateId;
		}
		if (State->Endpoints[Index].Id == 0 && Free == State->Endpoints.size())
		{
			Free = Index;
		}
	}
	if (Free == State->Endpoints.size())
	{
		return ETransportStatus::EndpointCapacity;
	}
	if (EndpointEpoch == std::numeric_limits<std::uint64_t>::max())
	{
		return ETransportStatus::IdentityExhausted;
	}
	const FEndpointHandle Endpoint{Identity, StableId, EndpointEpoch + 1};
	State->Endpoints[Free] = Endpoint;
	++EndpointEpoch;
	Out = Endpoint;
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::Connect(FEndpointHandle A, FEndpointHandle B, FPairHandle& OutPair,
	FDuplexPort& OutA, FDuplexPort& OutB) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (State->bShutdown)
	{
		return ETransportStatus::Closed;
	}
	if (!IsCurrent(A) || !IsCurrent(B))
	{
		return ETransportStatus::StaleEndpoint;
	}
	if (A == B || std::addressof(OutA) == std::addressof(OutB))
	{
		return ETransportStatus::InvalidPayload;
	}
	std::size_t Free = State->Pairs.size();
	for (std::size_t Index = 0; Index < State->Pairs.size(); ++Index)
	{
		const FPairEntry& Pair = State->Pairs[Index];
		if (Pair.Status == EPairStorage::Active && ((Pair.Anchor->A == A && Pair.Anchor->B == B)
			|| (Pair.Anchor->A == B && Pair.Anchor->B == A)))
		{
			return ETransportStatus::DuplicatePair;
		}
		if (Pair.Status == EPairStorage::Free && Pair.Anchor.IsUnique() && !Pair.Anchor->HasExternalSnapshots()
			&& Free == State->Pairs.size())
		{
			Free = Index;
		}
	}
	if (State->ActivePairs == State->Config.MaxActivePairs)
	{
		return ETransportStatus::PairCapacity;
	}
	if (PairEpoch == std::numeric_limits<std::uint64_t>::max())
	{
		return ETransportStatus::IdentityExhausted;
	}
	if (Free == State->Pairs.size())
	{
		std::uint32_t Reclaimed = 0;
		const ETransportStatus ReclaimStatus = Reclaim(*State, Reclaimed);
		for (std::size_t Index = 0; Index < State->Pairs.size(); ++Index)
		{
			if (State->Pairs[Index].Status == EPairStorage::Free)
			{
				Free = Index;
				break;
			}
		}
		if (Free == State->Pairs.size())
		{
			return ReclaimStatus == ETransportStatus::Success ? ETransportStatus::RetirementCapacity : ReclaimStatus;
		}
	}
	FPairEntry& Pair = State->Pairs[Free];
	const ETransportStatus Reset = Pair.Anchor->ResetQuiescent();
	if (Reset != ETransportStatus::Success)
	{
		return Reset;
	}
	if (State->Config.bEnableRequests)
	{
		const FPairHandle Binding{Identity, PairEpoch + 1, static_cast<std::uint32_t>(Free)};
		const auto Forward = Pair.Anchor->ForwardRequests.BindQuiescent(Binding, A, B);
		if (Forward != ETransportStatus::Success)
		{
			return Forward;
		}
		const auto Reverse = Pair.Anchor->ReverseRequests.BindQuiescent(Binding, B, A);
		if (Reverse != ETransportStatus::Success)
		{
			return Reverse;
		}
	}
	Pair.Anchor->Handle = {Identity, PairEpoch + 1, static_cast<std::uint32_t>(Free)};
	Pair.Anchor->A = A;
	Pair.Anchor->B = B;
	FDuplexPort CandidateA{FProducerPort(Pair.Anchor, true), FConsumerPort(Pair.Anchor, false)};
	FDuplexPort CandidateB{FProducerPort(Pair.Anchor, false), FConsumerPort(Pair.Anchor, true)};
	Pair.Status = EPairStorage::Active;
	Pair.Generation = ++PairEpoch;
	++State->ActivePairs;
	OutA = std::move(CandidateA);
	OutB = std::move(CandidateB);
	OutPair = {Identity, Pair.Generation, static_cast<std::uint32_t>(Free)};
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::OpenRequestRoles(FPairHandle Pair, FEndpointHandle Requester,
	FRequestProducer& OutProducer, FReplyConsumer& OutReplies, FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept
{
	if (!State || Pair.Registry != Identity || Pair.Generation == 0 || Pair.Slot >= State->Pairs.size())
	{
		return ETransportStatus::StalePair;
	}
	FPairEntry& Entry = State->Pairs[Pair.Slot];
	if (Entry.Status != EPairStorage::Active || Entry.Generation != Pair.Generation)
	{
		return ETransportStatus::StalePair;
	}
	if (!State->Config.bEnableRequests)
	{
		return ETransportStatus::NotPrepared;
	}
	if (!IsCurrent(Requester) || (Requester != Entry.Anchor->A && Requester != Entry.Anchor->B))
	{
		return ETransportStatus::StaleEndpoint;
	}
	return (Requester == Entry.Anchor->A ? Entry.Anchor->ForwardRequests : Entry.Anchor->ReverseRequests)
		.OpenRoles(OutProducer, OutReplies, OutReader, OutWriter);
}

ETransportStatus FEndpointRegistry::DisconnectPair(FPairHandle Pair) noexcept
{
	if (!State || Pair.Registry != Identity || Pair.Generation == 0 || Pair.Slot >= State->Pairs.size())
	{
		return ETransportStatus::StalePair;
	}
	FPairEntry& Entry = State->Pairs[Pair.Slot];
	if (Entry.Status != EPairStorage::Active || Entry.Generation != Pair.Generation)
	{
		return ETransportStatus::StalePair;
	}
	Retire(*State, Entry);
	return ETransportStatus::Success;
}

ETransportStatus FEndpointRegistry::DisconnectEndpoint(FEndpointHandle Endpoint) noexcept
{
	if (!IsCurrent(Endpoint))
	{
		return ETransportStatus::StaleEndpoint;
	}
	for (std::size_t Index = 0; Index < State->Pairs.size(); ++Index)
	{
		FPairEntry& Entry = State->Pairs[Index];
		if (Entry.Status == EPairStorage::Active && (Entry.Anchor->A == Endpoint || Entry.Anchor->B == Endpoint))
		{
			Retire(*State, Entry);
		}
	}
	for (std::size_t Index = 0; Index < State->Endpoints.size(); ++Index)
	{
		if (State->Endpoints[Index] == Endpoint)
		{
			State->Endpoints[Index] = {};
			break;
		}
	}
	return ETransportStatus::Success;
}

std::uint32_t FEndpointRegistry::ReclaimRetired() noexcept
{
	std::uint32_t Count = 0;
	if (State)
	{
		static_cast<void>(Reclaim(*State, Count));
	}
	return Count;
}

void FEndpointRegistry::Shutdown() noexcept
{
	if (!State)
	{
		return;
	}
	for (std::size_t Index = 0; Index < State->Pairs.size(); ++Index)
	{
		FPairEntry& Pair = State->Pairs[Index];
		Pair.Anchor->Close();
		if (Pair.Status == EPairStorage::Active)
		{
			Pair.Status = EPairStorage::Retired;
		}
	}
	for (std::size_t Index = 0; Index < State->Endpoints.size(); ++Index)
	{
		State->Endpoints[Index] = {};
	}
	State->ActivePairs = 0;
	State->bShutdown = true;
}
}
