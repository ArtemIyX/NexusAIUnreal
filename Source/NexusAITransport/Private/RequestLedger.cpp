#include "RequestState.h"
#include "Budget.h"

#include <bit>
#include <initializer_list>
namespace Nexus::AITransport
{
static U64 NextRequestFlow() noexcept
{
	static std::atomic_uint64_t NextFlow{1};
	return Detail::Issue(NextFlow);
}

static auto DescriptorQueueSlots(const FRequestLimits& Limits) noexcept
{
	return std::array{Limits.RequestQueueSlots, Limits.CancelQueueSlots, std::bit_ceil(Limits.MaxOutstanding)};
}

Status FRequestChannel::Measure(const FRequestLimits& Limits, FChannelCapacity& Out) noexcept
{
	constexpr U32 MaxOutstanding = 4096;
	constexpr U32 MaxDescriptorQueueSlots = 8192;
	constexpr U32 MaxInputClones = 64;
	const Size Outstanding = Limits.MaxOutstanding;
	if (!Outstanding || Outstanding > MaxOutstanding || (Limits.TraceRecords && Outstanding > Limits.TraceRecords)
		|| Limits.InputSnapshotClones > MaxInputClones || Limits.MaxRequestBytes > MaxInlinePayloadBytes
		|| Limits.MaxReplyBytes > MaxInlinePayloadBytes)
	{
		return Status::InvalidConfiguration;
	}
	auto QueueSlots = DescriptorQueueSlots(Limits);
	for (auto Slots : QueueSlots)
	{
		if (Slots > MaxDescriptorQueueSlots || !std::has_single_bit(Slots))
		{
			return Status::InvalidConfiguration;
		}
	}
	Detail::Budget Budget(Limits.MaxReservedBytes);
	for (auto Slots : QueueSlots)
	{
		FChannelCapacity Capacity;
		auto Measured = FRequestQueue::Measure({Slots, 0, Limits.MaxReservedBytes}, Capacity);
		if (Measured != Status::Success)
		{
			return Measured;
		}
		if (!Budget.add(Capacity.ReservedBytes))
		{
			return Status::CapacityExceeded;
		}
	}
	Size CloneCount = Outstanding * Limits.InputSnapshotClones;
	if (Outstanding > RuntimeSupport::FBuffer<FRequestSlot>::max_size()
		|| CloneCount > RuntimeSupport::FBuffer<FSnapshotLease>::max_size()
		|| !Budget.add(RuntimeSupport::SharedAllocationSize<FRequestState>())
		|| !Budget.add(sizeof(FRequestSlot), Outstanding) || !Budget.add(sizeof(FSnapshotLease), CloneCount))
	{
		return Status::CapacityExceeded;
	}
	Out = Budget.cost;
	return Status::Success;
}

Status FRequestChannel::Prepare(
	const FRequestLimits& Limits, FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept
{
	if (HasExternalReferences())
	{
		return Status::Busy;
	}
	FChannelCapacity Capacity;
	auto Result = Measure(Limits, Capacity);
	if (Result != Status::Success)
	{
		return Result;
	}
	if (Requester == Responder || !Requester.Generation || !Responder.Generation || !Requester.Id || !Responder.Id
		|| !Pair.Registry || !Pair.Generation)
	{
		return Status::InvalidConfiguration;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FRequestState>();
	if (!Candidate || !Candidate->Slots.TryResize(Limits.MaxOutstanding)
		|| !Candidate->SnapshotClones.TryResize(Limits.InputSnapshotClones * Limits.MaxOutstanding))
	{
		return Status::AllocationFailure;
	}
	auto QueueSlots = DescriptorQueueSlots(Limits);
	Size QueueIndex = 0;
	for (auto Queue : {&Candidate->Requests, &Candidate->Cancels, &Candidate->Replies})
	{
		Result = Queue->Prepare({QueueSlots[QueueIndex++], 0, Limits.MaxReservedBytes});
		if (Result != Status::Success)
		{
			return Result;
		}
	}
	Candidate->Limits = Limits;
	Candidate->Binding = {Pair, Requester, Responder, NextRequestFlow()};
	if (!Candidate->Binding.Flow)
	{
		return Status::IdentityExhausted;
	}
	State.swap(Candidate);
	return Result;
}

Status FRequestChannel::OpenRoles(FRequestProducer& OutProducer, FReplyConsumer& OutReplies, FRequestReader& OutReader,
	FReplyWriter& OutWriter) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (State->bRolesOpened)
	{
		return Status::RolesAlreadyOpened;
	}
	State->bRolesOpened = true;
	for (auto RoleState : {&OutProducer.State, &OutReplies.State, &OutReader.State, &OutWriter.State})
	{
		*RoleState = State;
	}
	return Status::Success;
}

bool FRequestChannel::HasExternalReferences() const noexcept
{
	return State && !State.IsUnique();
}

FRequestChannel::~FRequestChannel() noexcept
{
	RequestClose();
}

void FRequestChannel::RequestClose() noexcept
{
	if (State)
	{
		State->Requests.Close();
		State->Cancels.Close();
	}
}

void FRequestChannel::ClearQuiescentLeases() noexcept
{
	if (!State || HasExternalReferences())
	{
		return;
	}
	for (auto& Clone : State->SnapshotClones)
	{
		Clone.Reset();
	}
	for (auto& Slot : State->Slots)
	{
		Slot.InputSnapshot.Reset();
		Slot.Reply.Snapshot.Reset();
	}
}

Status FRequestChannel::ResetQuiescent() noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	auto Binding = State->Binding;
	return BindQuiescent(Binding.Pair, Binding.Requester, Binding.Responder);
}

Status FRequestChannel::BindQuiescent(FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (HasExternalReferences())
	{
		return Status::Busy;
	}
	auto& RequestState = *State;
	auto Queues = {&RequestState.Requests, &RequestState.Cancels, &RequestState.Replies};
	for (auto Queue : Queues)
	{
		if (Queue->Exhausted())
		{
			return Status::IdentityExhausted;
		}
	}
	auto Flow = NextRequestFlow();
	if (!Flow)
	{
		return Status::IdentityExhausted;
	}
	ClearQuiescentLeases();
	bool bReset = true;
	for (auto Queue : Queues)
	{
		const auto Result = Queue->ResetQuiescent();
		bReset = bReset && Result == Status::Success;
	}
	if (!bReset)
	{
		return Status::IdentityExhausted;
	}
	for (auto& Slot : RequestState.Slots)
	{
		Slot.Control.store(0, std::memory_order_relaxed);
		Slot.bTraceReserved = false;
		Slot.CancelTick.reset();
	}
	RequestState.Records.store(0, std::memory_order_relaxed);
	RequestState.Outstanding.store(0, std::memory_order_relaxed);
	RequestState.Binding = {Pair, Requester, Responder, Flow};
	RequestState.bRolesOpened = false;
	RequestState.bServerClosed = false;
	return Status::Success;
}
}
