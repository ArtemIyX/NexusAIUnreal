#include "RequestState.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <utility>

namespace Nexus::AITransport
{
namespace
{
std::atomic_uint64_t NextFlow{1};
}
std::uint64_t NextRequestFlow() noexcept
{
	std::uint64_t Candidate = NextFlow.load(std::memory_order_relaxed);
	while (Candidate != (std::numeric_limits<std::uint64_t>::max)())
	{
		if (NextFlow.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}
bool MatchesTicket(const FRequestState& State, FRequestTicket Ticket) noexcept
{
	return Ticket.Flow == State.Binding.Flow && Ticket.Flow != 0 && Ticket.Pair == State.Binding.Pair
		&& Ticket.Requester == State.Binding.Requester && Ticket.Slot < State.Slots.size()
		&& Ticket.Generation != 0 && Ticket.Generation <= MaxRequestGeneration;
}
bool ReserveRequestCredit(std::atomic_uint32_t& Count, std::uint32_t Limit) noexcept
{
	std::uint32_t Current = Count.load(std::memory_order_relaxed);
	// The opposite role only returns credit; bounded contention is retryable.
	for (unsigned Attempt = 0; Attempt < 16 && Current < Limit; ++Attempt)
	{
		if (Count.compare_exchange_weak(Current, Current + 1, std::memory_order_acq_rel, std::memory_order_relaxed))
		{
			return true;
		}
	}
	return false;
}
void CloseRequestIngress(FRequestState& State) noexcept
{
	State.Requests.Close();
	State.Cancels.Close();
}
void ClearRequestCloneBank(FRequestState& State, std::size_t Slot) noexcept
{
	const std::size_t Offset = Slot * State.Limits.InputSnapshotClones;
	for (std::size_t Index = 0; Index < State.Limits.InputSnapshotClones; ++Index)
	{
		State.SnapshotClones[Offset + Index].Reset();
	}
}
void ClearRequestLeases(FRequestState& State) noexcept
{
	for (FSnapshotLease& Lease : State.SnapshotClones)
	{
		Lease.Reset();
	}
	for (FRequestSlot& Slot : State.Slots)
	{
		Slot.InputSnapshot.Reset();
		Slot.Reply.Snapshot.Reset();
	}
}

FRequestChannel::~FRequestChannel() noexcept { RequestClose(); }
ETransportStatus FRequestChannel::Measure(const FRequestLimits& Limits, FChannelCapacity& Out) noexcept
{
	constexpr std::uint32_t MaxCount = 4096;
	constexpr std::uint32_t MaxQueue = 8192;
	constexpr std::uint32_t MaxInputClones = 64;
	if (Limits.MaxOutstanding == 0 || Limits.MaxOutstanding > MaxCount
		|| Limits.RequestQueueSlots == 0 || Limits.RequestQueueSlots > MaxQueue || !std::has_single_bit(Limits.RequestQueueSlots)
		|| Limits.CancelQueueSlots == 0 || Limits.CancelQueueSlots > MaxQueue || !std::has_single_bit(Limits.CancelQueueSlots)
		|| (Limits.TraceRecords != 0 && Limits.TraceRecords < Limits.MaxOutstanding)
		|| Limits.MaxRequestBytes > MaxInlinePayloadBytes || Limits.MaxReplyBytes > MaxInlinePayloadBytes
		|| Limits.InputSnapshotClones > MaxInputClones)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	FChannelCapacity Requests;
	FChannelCapacity Cancels;
	FChannelCapacity Replies;
	const FChannelConfig RequestConfig{Limits.RequestQueueSlots, 0, Limits.MaxReservedBytes};
	const FChannelConfig CancelConfig{Limits.CancelQueueSlots, 0, Limits.MaxReservedBytes};
	const FChannelConfig ReplyConfig{std::bit_ceil(Limits.MaxOutstanding), 0, Limits.MaxReservedBytes};
	for (const auto& Entry : {std::pair{RequestConfig, &Requests}, std::pair{CancelConfig, &Cancels}, std::pair{ReplyConfig, &Replies}})
	{
		const ETransportStatus Status = FRequestQueue::Measure(Entry.first, *Entry.second);
		if (Status != ETransportStatus::Success)
		{
			return Status;
		}
	}
	std::size_t Total = RuntimeSupport::SharedAllocationSize<FRequestState>();
	const std::size_t Budget = (std::min)(Limits.MaxReservedBytes,
		static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)()));
	if (Total > Budget || Limits.MaxOutstanding > RuntimeSupport::FBuffer<FRequestSlot>::max_size()
		|| Limits.MaxOutstanding > (Budget - Total) / sizeof(FRequestSlot))
	{
		return ETransportStatus::CapacityExceeded;
	}
	Total += static_cast<std::size_t>(Limits.MaxOutstanding) * sizeof(FRequestSlot);
	const std::size_t CloneBudget = Limits.InputSnapshotClones;
	if (CloneBudget != 0 && Limits.MaxOutstanding > RuntimeSupport::FBuffer<FSnapshotLease>::max_size() / CloneBudget)
	{
		return ETransportStatus::CapacityExceeded;
	}
	const std::size_t CloneCount = static_cast<std::size_t>(Limits.MaxOutstanding) * CloneBudget;
	if (CloneCount > (Budget - Total) / sizeof(FSnapshotLease))
	{
		return ETransportStatus::CapacityExceeded;
	}
	Total += CloneCount * sizeof(FSnapshotLease);
	for (std::size_t Bytes : {Requests.ReservedBytes, Cancels.ReservedBytes, Replies.ReservedBytes})
	{
		if (Bytes > Budget - Total)
		{
			return ETransportStatus::CapacityExceeded;
		}
		Total += Bytes;
	}
	Out = {Total, Limits.InputSnapshotClones != 0 ? 6U : 5U};
	return ETransportStatus::Success;
}
ETransportStatus FRequestChannel::Prepare(const FRequestLimits& Limits, FPairHandle Pair,
	FEndpointHandle Requester, FEndpointHandle Responder) noexcept
{
	if (HasExternalReferences())
	{
		return ETransportStatus::Busy;
	}
	FChannelCapacity Capacity;
	const ETransportStatus Measured = Measure(Limits, Capacity);
	if (Measured != ETransportStatus::Success)
	{
		return Measured;
	}
	if (Pair.Registry == 0 || Pair.Generation == 0 || Requester.Id == 0 || Requester.Generation == 0
		|| Responder.Id == 0 || Responder.Generation == 0 || Requester == Responder)
	{
		return ETransportStatus::InvalidConfiguration;
	}
	auto Candidate = RuntimeSupport::TryMakeShared<FRequestState>();
	if (!Candidate || !Candidate->Slots.TryResize(Limits.MaxOutstanding)
		|| !Candidate->SnapshotClones.TryResize(static_cast<std::size_t>(Limits.MaxOutstanding) * Limits.InputSnapshotClones))
	{
		return ETransportStatus::AllocationFailure;
	}
	const ETransportStatus Requests = Candidate->Requests.Prepare({Limits.RequestQueueSlots, 0, Limits.MaxReservedBytes});
	if (Requests != ETransportStatus::Success)
	{
		return Requests;
	}
	const ETransportStatus Cancels = Candidate->Cancels.Prepare({Limits.CancelQueueSlots, 0, Limits.MaxReservedBytes});
	if (Cancels != ETransportStatus::Success)
	{
		return Cancels;
	}
	const ETransportStatus Replies = Candidate->Replies.Prepare({std::bit_ceil(Limits.MaxOutstanding), 0, Limits.MaxReservedBytes});
	if (Replies != ETransportStatus::Success)
	{
		return Replies;
	}
	const std::uint64_t Flow = NextRequestFlow();
	if (Flow == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	Candidate->Limits = Limits;
	Candidate->Binding = {Pair, Requester, Responder, Flow};
	State.swap(Candidate);
	return ETransportStatus::Success;
}
ETransportStatus FRequestChannel::OpenRoles(FRequestProducer& OutProducer, FReplyConsumer& OutReplies,
	FRequestReader& OutReader, FReplyWriter& OutWriter) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (State->bRolesOpened)
	{
		return ETransportStatus::RolesAlreadyOpened;
	}
	FRequestProducer Producer;
	FReplyConsumer Replies;
	FRequestReader Reader;
	FReplyWriter Writer;
	Producer.State = State;
	Replies.State = State;
	Reader.State = State;
	Writer.State = State;
	State->bRolesOpened = true;
	OutProducer = std::move(Producer);
	OutReplies = std::move(Replies);
	OutReader = std::move(Reader);
	OutWriter = std::move(Writer);
	return ETransportStatus::Success;
}
void FRequestChannel::RequestClose() noexcept
{
	if (State)
	{
		CloseRequestIngress(*State);
	}
}
bool FRequestChannel::HasExternalReferences() const noexcept { return State && !State.IsUnique(); }
void FRequestChannel::ClearQuiescentLeases() noexcept
{
	if (State && State.IsUnique())
	{
		ClearRequestLeases(*State);
	}
}
ETransportStatus FRequestChannel::ResetQuiescent() noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	return BindQuiescent(State->Binding.Pair, State->Binding.Requester, State->Binding.Responder);
}
ETransportStatus FRequestChannel::BindQuiescent(FPairHandle Pair, FEndpointHandle Requester, FEndpointHandle Responder) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (!State.IsUnique())
	{
		return ETransportStatus::Busy;
	}
	if (State->Requests.PrepareGeneration == (std::numeric_limits<std::uint64_t>::max)()
		|| State->Cancels.PrepareGeneration == (std::numeric_limits<std::uint64_t>::max)()
		|| State->Replies.PrepareGeneration == (std::numeric_limits<std::uint64_t>::max)())
	{
		return ETransportStatus::IdentityExhausted;
	}
	const std::uint64_t Flow = NextRequestFlow();
	if (Flow == 0)
	{
		return ETransportStatus::IdentityExhausted;
	}
	ClearRequestLeases(*State);
	const auto Requests = State->Requests.ResetQuiescent();
	const auto Cancels = State->Cancels.ResetQuiescent();
	const auto Replies = State->Replies.ResetQuiescent();
	if (Requests != ETransportStatus::Success || Cancels != ETransportStatus::Success || Replies != ETransportStatus::Success)
	{
		return ETransportStatus::IdentityExhausted;
	}
	for (FRequestSlot& Slot : State->Slots)
	{
		Slot.Control.store(0, std::memory_order_relaxed);
		Slot.bTraceReserved = false;
		Slot.CancelTick.reset();
	}
	State->Outstanding.store(0, std::memory_order_relaxed);
	State->Records.store(0, std::memory_order_relaxed);
	State->Binding = {Pair, Requester, Responder, Flow};
	State->bRolesOpened = false;
	State->bServerClosed = false;
	return ETransportStatus::Success;
}
}
