#include "AITransport/EndpointRegistry.h"
#include "EndpointRegistryState.h"
#include "Budget.h"
#include "RequestState.h"

#include <algorithm>
#include <atomic>
#include <utility>

namespace Nexus::AITransport
{

FProducerPort::FProducerPort(PairRef InState, bool bInForward) noexcept
	: State(std::move(InState))
	, bForward(bInForward)
{
}

FConsumerPort::FConsumerPort(PairRef InState, bool bInForward) noexcept
	: State(std::move(InState))
	, bForward(bInForward)
{
}

Status FProducerPort::Describe(FProducerPortDescription& Out) const noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	auto& Pair = *State;
	Out = {
		Pair.Handle, Pair.Endpoint(bForward), Pair.Endpoint(!bForward), Pair.PayloadLimit, false, {}, Pair.QueueSlots};
	Out.bSnapshotsEnabled = Pair.Snapshots(bForward).Describe(Out.Snapshots) == Status::Success;
	return Status::Success;
}

Status FProducerPort::TrySend(U32 Schema, ByteView Payload) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (!Schema || State->PayloadLimit < Payload.size())
	{
		return Status::InvalidPayload;
	}
	FWireMessage Message;
	Message.Header = {State->Endpoint(bForward), State->Endpoint(!bForward), Schema};
	Detail::Fill(Message, Payload);
	return State->Messages(bForward).TryPush(Message);
}

Status FProducerPort::TryPublishSnapshot(U32 Schema, U64 Revision, ByteView Bytes) noexcept
{
	return State ? State->Snapshots(bForward).TryPublish(Schema, Revision, Bytes) : Status::NotPrepared;
}

Status FProducerPort::TryAcquirePublishedSnapshot(FSnapshotLease& Out) const noexcept
{
	return State ? State->Snapshots(bForward).TryAcquireLatest(Out) : Status::NotPrepared;
}

Status FConsumerPort::TryAcquireSnapshot(FSnapshotLease& Out) const noexcept
{
	return State ? State->Snapshots(bForward).TryAcquireLatest(Out) : Status::NotPrepared;
}

Status FConsumerPort::TryReceive(FWireMessage& Out) noexcept
{
	return State ? State->Messages(bForward).TryPop(Out) : Status::NotPrepared;
}

void FPairState::Close() noexcept
{
	Forward.Close();
	Reverse.Close();
	ForwardRequests.RequestClose();
	ReverseRequests.RequestClose();
	ForwardSnapshots.Close();
	ReverseSnapshots.Close();
}

bool FPairState::HasExternalSnapshots() noexcept
{
	for (bool bForward : {true, false})
	{
		if (Requests(bForward).HasExternalReferences())
		{
			return true;
		}
	}
	// Ledger leases belong to the pair. Release them before testing child-pool uniqueness.
	for (bool bForward : {true, false})
	{
		Requests(bForward).ClearQuiescentLeases();
	}
	return ForwardSnapshots.HasExternalReferences() || ReverseSnapshots.HasExternalReferences();
}

Status FPairState::ResetQuiescent() noexcept
{
	if (HasExternalSnapshots())
	{
		return Status::Busy;
	}
	if (bRequestsEnabled)
	{
		auto ForwardResult = ForwardRequests.ResetQuiescent();
		auto ReverseResult = ReverseRequests.ResetQuiescent();
		if (ForwardResult != Status::Success)
		{
			return ForwardResult;
		}
		if (ReverseResult != Status::Success)
		{
			return ReverseResult;
		}
	}
	for (bool bForward : {true, false})
	{
		auto Result = Snapshots(bForward).ResetQuiescent();
		if (Result != Status::Success && Result != Status::NotPrepared)
		{
			return Result;
		}
	}
	for (bool bForward : {true, false})
	{
		(void)Messages(bForward).ResetQuiescent();
	}
	Handle = {};
	A = {};
	B = {};
	return Status::Success;
}

Status FPairState::Setup(const FEndpointRegistryConfig& Config, FPairHandle Seed) noexcept
{
	PayloadLimit = Config.Channel.MaxPayloadBytes;
	QueueSlots = Config.Channel.Slots;
	bRequestsEnabled = Config.bEnableRequests;
	for (bool bForward : {true, false})
	{
		auto Result = Messages(bForward).Prepare(Config.Channel);
		if (Result != Status::Success)
		{
			return Result;
		}
	}
	if (Config.bEnableSnapshots)
	{
		for (bool bForward : {true, false})
		{
			auto Result = Snapshots(bForward).Prepare(Config.Snapshots);
			if (Result != Status::Success)
			{
				return Result;
			}
		}
	}
	if (bRequestsEnabled)
	{
		for (bool bForward : {true, false})
		{
			auto Result = Requests(bForward).Prepare(
				Config.Requests, Seed, {Seed.Registry, bForward ? 1u : 2u, 1}, {Seed.Registry, bForward ? 2u : 1u, 1});
			if (Result != Status::Success)
			{
				return Result;
			}
		}
	}
	return Status::Success;
}

void FEndpointRegistryState::Retire(FPairEntry& Entry) noexcept
{
	Entry.Anchor->Close();
	Entry.Status = EPairStorage::Retired;
	--ActivePairs;
}

Status FEndpointRegistryState::Collect(U32& Count) noexcept
{
	auto FirstFailure = Status::Success;
	for (FPairEntry& Entry : Pairs)
	{
		if (Entry.Status != EPairStorage::Retired || Entry.HasExternalReferences())
		{
			continue;
		}
		auto Result = Entry.Anchor->ResetQuiescent();
		if (Result == Status::Success)
		{
			++Count;
			Entry.Status = EPairStorage::Free;
			if (bShutdown)
			{
				Entry.Anchor->Close();
			}
		}
		else if (FirstFailure == Status::Success)
		{
			FirstFailure = Result;
		}
	}
	return FirstFailure;
}
namespace
{
std::atomic_uint64_t RegistryIds{1};
}

FEndpointRegistry::FEndpointRegistry() noexcept
	: Identity(Detail::Issue(RegistryIds))
{
}

FEndpointRegistry::~FEndpointRegistry() noexcept
{
	Shutdown();
}

Status FEndpointRegistry::Measure(const FEndpointRegistryConfig& Config, FChannelCapacity& Out) noexcept
{
	const Size PairSlots = Config.PairStorageSlots;
	if (PairSlots < Config.MaxActivePairs)
	{
		return Status::InvalidConfiguration;
	}
	FChannelCapacity UnitCapacity;
	auto Result = FWireChannel::Measure(Config.Channel, UnitCapacity);
	if (Result != Status::Success)
	{
		return Result;
	}
	Detail::Budget Budget(Config.MaxReservedBytes);
	if (PairSlots > RuntimeSupport::FBuffer<FPairEntry>::max_size()
		|| static_cast<Size>(Config.MaxEndpoints) > RuntimeSupport::FBuffer<FEndpointHandle>::max_size()
		|| !Budget.add(sizeof(FEndpointRegistryState)) || !Budget.add(sizeof(FEndpointHandle), Config.MaxEndpoints)
		|| !Budget.add(sizeof(FPairEntry), PairSlots)
		|| !Budget.add(RuntimeSupport::SharedAllocationSize<FPairState>(), PairSlots, PairSlots)
		|| !Budget.duplex(UnitCapacity, PairSlots))
	{
		return Status::CapacityExceeded;
	}
	if (Config.bEnableSnapshots)
	{
		Result = FSnapshotStore::Measure(Config.Snapshots, UnitCapacity);
		if (Result != Status::Success)
		{
			return Result;
		}
		if (!Budget.duplex(UnitCapacity, PairSlots))
		{
			return Status::CapacityExceeded;
		}
	}
	if (Config.bEnableRequests)
	{
		Result = FRequestChannel::Measure(Config.Requests, UnitCapacity);
		if (Result != Status::Success)
		{
			return Result;
		}
		if (!Budget.duplex(UnitCapacity, PairSlots))
		{
			return Status::CapacityExceeded;
		}
	}
	Out = Budget.cost;
	return Status::Success;
}

Status FEndpointRegistry::Prepare(const FEndpointRegistryConfig& Config) noexcept
{
	if (State)
	{
		for (const FPairEntry& Entry : State->Pairs)
		{
			if (Entry.HasExternalReferences())
			{
				return Status::Busy;
			}
		}
	}
	if (!Identity)
	{
		return Status::IdentityExhausted;
	}
	FChannelCapacity Capacity;
	auto Result = Measure(Config, Capacity);
	if (Result != Status::Success)
	{
		return Result;
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FEndpointRegistryState>();
	if (!Candidate || (Config.MaxEndpoints && !Candidate->Endpoints.TryResize(Config.MaxEndpoints))
		|| (Config.PairStorageSlots && !Candidate->Pairs.TryResize(Config.PairStorageSlots)))
	{
		return Status::AllocationFailure;
	}
	Candidate->Capacity = Capacity;
	Candidate->Config = Config;
	U32 SlotIndex = 0;
	for (FPairEntry& Entry : Candidate->Pairs)
	{
		auto Pair = RuntimeSupport::TryMakeShared<FPairState>();
		if (!Pair)
		{
			return Status::AllocationFailure;
		}
		Result = Pair->Setup(Config, {Identity, 1, SlotIndex++});
		if (Result != Status::Success)
		{
			return Result;
		}
		Entry.Anchor.swap(Pair);
	}
	State.swap(Candidate);
	return Status::Success;
}

Status FEndpointRegistry::Ready() const noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	return State->bShutdown ? Status::Closed : Status::Success;
}

Status FEndpointRegistry::Describe(FEndpointRegistryDescription& Out) const noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	Out = {Identity, State->Config, State->Capacity, State->bShutdown};
	return Status::Success;
}

Status FEndpointRegistry::ValidateOwnedRequestBindings(std::span<const FRequestBinding> ServerBindings) const noexcept
{
	auto Result = Ready();
	if (Result != Status::Success)
	{
		return Result;
	}
	for (const FPairEntry& Entry : State->Pairs)
	{
		for (bool bForward : {true, false})
		{
			const auto& Request = Entry.Anchor->Requests(bForward).State;
			if (!Request || !Request->bRolesOpened || Request->bServerClosed.load(std::memory_order_acquire))
			{
				continue;
			}
			if (Request->Binding.Pair.Registry != Identity
				|| std::find(ServerBindings.begin(), ServerBindings.end(), Request->Binding) == ServerBindings.end())
			{
				return Status::InvalidConfiguration;
			}
		}
	}
	return Result;
}

bool FEndpointRegistry::IsCurrent(FEndpointHandle Handle) const noexcept
{
	if (!State || Handle.Registry != Identity || !Handle.Id || !Handle.Generation)
	{
		return false;
	}
	for (const FEndpointHandle& Endpoint : State->Endpoints)
	{
		if (Endpoint == Handle)
		{
			return true;
		}
	}
	return false;
}

Status FEndpointRegistry::RegisterEndpoint(U64 Id, FEndpointHandle& Out) noexcept
{
	auto Result = Ready();
	if (Result != Status::Success)
	{
		return Result;
	}
	if (!Id)
	{
		return Status::InvalidPayload;
	}
	FEndpointHandle* Vacant = nullptr;
	for (auto& Endpoint : State->Endpoints)
	{
		if (Endpoint.Id == Id)
		{
			return Status::DuplicateId;
		}
		if (!Vacant && !Endpoint.Id)
		{
			Vacant = &Endpoint;
		}
	}
	if (!Vacant)
	{
		return Status::EndpointCapacity;
	}
	if (EndpointEpoch == UINT64_MAX)
	{
		return Status::IdentityExhausted;
	}
	*Vacant = {Identity, Id, ++EndpointEpoch};
	Out = *Vacant;
	return Result;
}

Status FEndpointRegistry::Connect(FEndpointHandle EndpointA, FEndpointHandle EndpointB, FPairHandle& OutPair,
	FDuplexPort& OutA, FDuplexPort& OutB) noexcept
{
	auto Result = Ready();
	if (Result != Status::Success)
	{
		return Result;
	}
	if (!IsCurrent(EndpointA) || !IsCurrent(EndpointB))
	{
		return Status::StaleEndpoint;
	}
	if (EndpointA == EndpointB || &OutA == &OutB)
	{
		return Status::InvalidPayload;
	}
	auto& Pairs = State->Pairs;
	Size FreeSlot = Pairs.size();
	for (Size SlotIndex = 0; SlotIndex < Pairs.size(); ++SlotIndex)
	{
		auto& Entry = Pairs[SlotIndex];
		if (Entry.Status == EPairStorage::Active && Entry.Anchor->Includes(EndpointA)
			&& Entry.Anchor->Includes(EndpointB))
		{
			return Status::DuplicatePair;
		}
		if (Entry.Status == EPairStorage::Free && !Entry.HasExternalReferences() && SlotIndex < FreeSlot)
		{
			FreeSlot = SlotIndex;
		}
	}
	if (State->ActivePairs == State->Config.MaxActivePairs)
	{
		return Status::PairCapacity;
	}
	if (PairEpoch == UINT64_MAX)
	{
		return Status::IdentityExhausted;
	}
	if (FreeSlot == Pairs.size())
	{
		U32 Reclaimed = 0;
		const Status ReclaimResult = State->Collect(Reclaimed);
		FreeSlot = 0;
		while (FreeSlot < Pairs.size() && Pairs[FreeSlot].Status != EPairStorage::Free)
		{
			++FreeSlot;
		}
		if (FreeSlot == Pairs.size())
		{
			return ReclaimResult == Status::Success ? Status::RetirementCapacity : ReclaimResult;
		}
	}
	auto& Entry = Pairs[FreeSlot];
	auto& Pair = Entry.Anchor;
	Result = Pair->ResetQuiescent();
	if (Result != Status::Success)
	{
		return Result;
	}
	const FPairHandle Handle{Identity, PairEpoch + 1, static_cast<U32>(FreeSlot)};
	if (State->Config.bEnableRequests)
	{
		for (bool bForward : {true, false})
		{
			Result = Pair->Requests(bForward).BindQuiescent(
				Handle, bForward ? EndpointA : EndpointB, bForward ? EndpointB : EndpointA);
			if (Result != Status::Success)
			{
				return Result;
			}
		}
	}
	Pair->A = EndpointA;
	Pair->B = EndpointB;
	Pair->Handle = Handle;
	Entry.Generation = ++PairEpoch;
	Entry.Status = EPairStorage::Active;
	++State->ActivePairs;
	OutA = {FProducerPort(Pair, true), FConsumerPort(Pair, false)};
	OutB = {FProducerPort(Pair, false), FConsumerPort(Pair, true)};
	OutPair = Handle;
	return Status::Success;
}

FPairEntry* FEndpointRegistry::Find(FPairHandle Handle) noexcept
{
	if (!State || !Handle.Generation || Handle.Registry != Identity || Handle.Slot >= State->Pairs.size())
	{
		return nullptr;
	}
	auto& Entry = State->Pairs[Handle.Slot];
	return Entry.Generation == Handle.Generation && Entry.Status == EPairStorage::Active ? &Entry : nullptr;
}

Status FEndpointRegistry::OpenRequestRoles(FPairHandle Handle, FEndpointHandle Requester, FRequestProducer& OutProducer,
	FReplyConsumer& OutReplies, FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept
{
	auto Entry = Find(Handle);
	if (!Entry)
	{
		return Status::StalePair;
	}
	if (!State->Config.bEnableRequests)
	{
		return Status::NotPrepared;
	}
	auto& Pair = *Entry->Anchor;
	if (!Pair.Includes(Requester) || !IsCurrent(Requester))
	{
		return Status::StaleEndpoint;
	}
	return Pair.Requests(Pair.A == Requester).OpenRoles(OutProducer, OutReplies, OutReader, OutWriter);
}

Status FEndpointRegistry::DisconnectPair(FPairHandle Handle) noexcept
{
	auto Entry = Find(Handle);
	if (!Entry)
	{
		return Status::StalePair;
	}
	State->Retire(*Entry);
	return Status::Success;
}

Status FEndpointRegistry::DisconnectEndpoint(FEndpointHandle Handle) noexcept
{
	if (!IsCurrent(Handle))
	{
		return Status::StaleEndpoint;
	}
	for (auto& Entry : State->Pairs)
	{
		if (Entry.Status == EPairStorage::Active && Entry.Anchor->Includes(Handle))
		{
			State->Retire(Entry);
		}
	}
	for (auto& Endpoint : State->Endpoints)
	{
		if (Endpoint == Handle)
		{
			Endpoint = {};
			break;
		}
	}
	return Status::Success;
}

U32 FEndpointRegistry::ReclaimRetired() noexcept
{
	U32 Reclaimed = 0;
	if (State)
	{
		(void)State->Collect(Reclaimed);
	}
	return Reclaimed;
}

void FEndpointRegistry::Shutdown() noexcept
{
	if (!State)
	{
		return;
	}
	for (auto& Entry : State->Pairs)
	{
		if (Entry.Status == EPairStorage::Active)
		{
			State->Retire(Entry);
		}
		else
		{
			Entry.Anchor->Close();
		}
	}
	for (auto& Endpoint : State->Endpoints)
	{
		Endpoint = {};
	}
	State->bShutdown = true;
	State->ActivePairs = 0;
}
}
