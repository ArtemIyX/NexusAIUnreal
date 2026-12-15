#include "AITransport/RequestPorts.h"
#include "RequestState.h"
#include "Budget.h"
#include <cstdlib>
#include <utility>
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
#include <thread>
#endif
namespace Nexus::AITransport
{
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
namespace Tests
{
FRequestPublicationSeam RequestBeforePublish, RequestPublished, ReplyPublished;
namespace RequestTestHooks
{
void ArmBeforePublish() noexcept
{
	auto& Seam = RequestBeforePublish;
	Seam.Release.store(false, std::memory_order_relaxed);
	Seam.Reached.store(false, std::memory_order_relaxed);
	Seam.Enabled.store(true, std::memory_order_release);
}

bool BeforePublishReached() noexcept
{
	return RequestBeforePublish.Reached.load(std::memory_order_acquire);
}

bool AwaitBeforePublish(U32 MaxYields) noexcept
{
	while (MaxYields-- && !BeforePublishReached())
	{
		std::this_thread::yield();
	}
	return BeforePublishReached();
}

void ReleaseBeforePublish() noexcept
{
	auto& Seam = RequestBeforePublish;
	Seam.Enabled.store(false, std::memory_order_release);
	Seam.Release.store(true, std::memory_order_release);
	Seam.Release.notify_all();
}
}
}
#endif
using FRequestStateRef = RuntimeSupport::TShared<FRequestState>;
static FRequestSlot* FindRequestSlot(const FRequestStateRef& RequestState, const FRequestTicket& Ticket) noexcept
{
	if (!RequestState || !Ticket.Flow || !Ticket.Generation || Ticket.Generation > MaxRequestGeneration
		|| Ticket.Slot >= RequestState->Slots.size())
	{
		return nullptr;
	}
	auto& Binding = RequestState->Binding;
	if (Binding.Flow != Ticket.Flow || Binding.Pair != Ticket.Pair || Binding.Requester != Ticket.Requester)
	{
		return nullptr;
	}
	return &RequestState->Slots[Ticket.Slot];
}

FAdmissionCredit::FAdmissionCredit(FAdmissionCredit&& Other) noexcept
	: State(std::move(Other.State))
{
}

FAdmissionCredit::~FAdmissionCredit() noexcept
{
	Reset();
}

void FAdmissionCredit::Reset() noexcept
{
	if (State)
	{
		State->Records.fetch_sub(1, std::memory_order_release);
		State.reset();
	}
}

FAdmissionCredit& FAdmissionCredit::operator=(FAdmissionCredit&& Other) noexcept
{
	if (this != &Other)
	{
		State.swap(Other.State);
		Other.Reset();
	}
	return *this;
}

FOwnedRequest::FOwnedRequest(FOwnedRequest&& Other) noexcept
{
	*this = std::move(Other);
}

FOwnedRequest& FOwnedRequest::operator=(FOwnedRequest&& Other) noexcept
{
	if (this != &Other)
	{
		State.swap(Other.State);
		std::swap(Ticket, Other.Ticket);
		Other.Reset();
	}
	return *this;
}

FOwnedRequest::~FOwnedRequest() noexcept
{
	Reset();
}

void FOwnedRequest::Reset() noexcept
{
	if (auto Slot = FindRequestSlot(State, Ticket))
	{
		Slot->Transition(Ticket.Generation, ERequestPhase::Owned, ERequestPhase::Abandoned, std::memory_order_release);
	}
	Ticket = {};
	State.reset();
}

FRequestSlot* FOwnedRequest::Current() const noexcept
{
	auto Slot = FindRequestSlot(State, Ticket);
	if (Slot && Slot->Control.load(std::memory_order_acquire) == RequestWord(Ticket.Generation, ERequestPhase::Owned))
	{
		return Slot;
	}
	return nullptr;
}

bool FOwnedRequest::IsValid() const noexcept
{
	return Current() != nullptr;
}

FRequestMetadata FOwnedRequest::GetMetadata() const noexcept
{
	if (auto Slot = Current())
	{
		return Slot->Metadata;
	}
	return {};
}

ByteView FOwnedRequest::GetPayload() const noexcept
{
	if (auto Slot = Current())
	{
		return {Slot->Payload.data(), Slot->PayloadBytes};
	}
	return {};
}

bool FOwnedRequest::HasSnapshot() const noexcept
{
	auto Slot = Current();
	return Slot && Slot->InputSnapshot.IsValid();
}

Status FOwnedRequest::GetSnapshotView(FRequestSnapshotView& Out) const noexcept
{
	auto Slot = Current();
	if (!Slot)
	{
		return Status::StaleTicket;
	}
	auto& Snapshot = Slot->InputSnapshot;
	Out = {Snapshot.IsValid(), Snapshot.GetKey(), Snapshot.GetSchema(), Snapshot.GetBytes()};
	return Status::Success;
}

FSnapshotKey FOwnedRequest::GetSnapshotKey() const noexcept
{
	if (auto Slot = Current())
	{
		return Slot->InputSnapshot.GetKey();
	}
	return {};
}

U32 FOwnedRequest::GetSnapshotSchema() const noexcept
{
	if (auto Slot = Current())
	{
		return Slot->InputSnapshot.GetSchema();
	}
	return 0;
}

ByteView FOwnedRequest::GetSnapshotBytes() const noexcept
{
	if (auto Slot = Current())
	{
		return Slot->InputSnapshot.GetBytes();
	}
	return {};
}

U32 FOwnedRequest::GetSnapshotCloneBudget() const noexcept
{
	return Current() ? State->Limits.InputSnapshotClones : 0;
}

Status FOwnedRequest::CloneSnapshot(FSnapshotLease& Out) const noexcept
{
	auto Slot = Current();
	if (!Slot || !Slot->InputSnapshot.IsValid())
	{
		return Status::Empty;
	}
	auto CloneBank = State->Bank(Ticket.Slot);
	if (Slot->SnapshotClonesTaken >= CloneBank.size())
	{
		return Status::CloneBudgetExhausted;
	}
	Out = std::move(CloneBank[Slot->SnapshotClonesTaken++]);
	return Status::Success;
}

std::optional<U64> FOwnedRequest::GetCancelAdmissionTick() const noexcept
{
	if (auto Slot = Current())
	{
		return Slot->CancelTick;
	}
	return {};
}

FAdmissionCredit FOwnedRequest::TakeAdmissionCredit() noexcept
{
	FAdmissionCredit Credit;
	auto Slot = Current();
	if (Slot && std::exchange(Slot->bTraceReserved, false))
	{
		Credit.State = State;
	}
	return Credit;
}

FRequestBinding FRequestReader::GetBinding() const noexcept
{
	return State ? State->Binding : FRequestBinding{};
}

FRequestLimits FRequestReader::GetLimits() const noexcept
{
	return State ? State->Limits : FRequestLimits{};
}

FRequestBinding FReplyWriter::GetBinding() const noexcept
{
	return State ? State->Binding : FRequestBinding{};
}

FRequestLimits FReplyWriter::GetLimits() const noexcept
{
	return State ? State->Limits : FRequestLimits{};
}

FRequestBinding FRequestProducer::GetBinding() const noexcept
{
	return State ? State->Binding : FRequestBinding{};
}

FRequestLimits FRequestProducer::GetLimits() const noexcept
{
	return State ? State->Limits : FRequestLimits{};
}

FRequestBinding FReplyConsumer::GetBinding() const noexcept
{
	return State ? State->Binding : FRequestBinding{};
}

FRequestLimits FReplyConsumer::GetLimits() const noexcept
{
	return State ? State->Limits : FRequestLimits{};
}

static void StopInput(const FRequestStateRef& RequestState) noexcept
{
	if (RequestState)
	{
		RequestState->Requests.Close();
		RequestState->Cancels.Close();
	}
}

void FRequestProducer::RequestClose() noexcept
{
	StopInput(State);
}

void FReplyWriter::RequestClose() noexcept
{
	StopInput(State);
}

bool FRequestProducer::HasIssuedRequests() const noexcept
{
	if (State)
	{
		for (auto& Slot : State->Slots)
		{
			if (Slot.Control.load(std::memory_order_acquire) > RequestPhaseMask)
			{
				return true;
			}
		}
	}
	return false;
}

bool FRequestProducer::IsClosed() const noexcept
{
	FChannelCutoff Cutoff;
	return !State || State->bServerClosed.load(std::memory_order_acquire)
		|| State->Requests.CaptureCutoff(Cutoff) != Status::Success || Cutoff.IsClosed();
}

static bool ReserveCredit(std::atomic_uint32_t& Count, U32 Limit) noexcept
{
	auto Current = Count.load(std::memory_order_relaxed);
	constexpr int MaxAttempts = 16;
	// The opposite role only returns credit, so callers may retry after contention.
	for (int Attempt = 0; Attempt < MaxAttempts && Current < Limit; ++Attempt)
	{
		if (Count.compare_exchange_weak(Current, Current + 1, std::memory_order_acq_rel, std::memory_order_relaxed))
		{
			return true;
		}
	}
	return false;
}

Status FRequestProducer::TryRequest(
	const FRequestSubmission& Submission, const FSnapshotLease* Snapshot, FRequestTicket& Out) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	auto& RequestState = *State;
	auto& Limits = RequestState.Limits;
	if (!Submission.Schema || !Submission.Sequence || Submission.Payload.size() > Limits.MaxRequestBytes
		|| (Snapshot && (!Snapshot->IsValid() || Snapshot->GetBytes().size() > Limits.MaxSnapshotBytes)))
	{
		return Status::InvalidPayload;
	}
	FChannelCutoff Ingress;
	(void)RequestState.Requests.CaptureCutoff(Ingress);
	if (Ingress.IsClosed())
	{
		return Status::Closed;
	}
	if (!ReserveCredit(RequestState.Outstanding, Limits.MaxOutstanding))
	{
		return Status::RequestCapacity;
	}
	const bool bTrace = Limits.TraceRecords != 0;
	if (bTrace && !ReserveCredit(RequestState.Records, Limits.TraceRecords))
	{
		RequestState.Outstanding.fetch_sub(1, std::memory_order_release);
		return Status::RecordingFull;
	}
	auto ReturnCredits = [&](Status Result) {
		if (bTrace)
		{
			RequestState.Records.fetch_sub(1, std::memory_order_release);
		}
		RequestState.Outstanding.fetch_sub(1, std::memory_order_release);
		return Result;
	};
	FSnapshotLease InputSnapshot;
	if (Snapshot)
	{
		auto Result = Snapshot->TryClone(InputSnapshot);
		if (Result != Status::Success)
		{
			return ReturnCredits(Result);
		}
	}
	Status UnavailableReason = Status::RequestCapacity;
	for (U32 Index = 0; Index < Limits.MaxOutstanding; ++Index)
	{
		auto& Slot = RequestState.Slots[Index];
		auto ControlWord = Slot.Control.load(std::memory_order_acquire);
		if (RequestPhase(ControlWord) != ERequestPhase::Free)
		{
			continue;
		}
		auto Generation = (ControlWord >> RequestPhaseBits) + 1;
		if (Generation > MaxRequestGeneration)
		{
			UnavailableReason = Status::IdentityExhausted;
			continue;
		}
		if (!Slot.Control.compare_exchange_strong(ControlWord, RequestWord(Generation, ERequestPhase::Reserved),
				std::memory_order_acq_rel, std::memory_order_acquire))
		{
			continue;
		}
		auto RollbackSlot = [&](Status Result) {
			RequestState.DropInput(Index);
			Slot.bTraceReserved = false;
			Slot.Control.store(RequestWord(Generation, ERequestPhase::Free), std::memory_order_release);
			return ReturnCredits(Result);
		};
		Slot.SnapshotClonesTaken = 0;
		if (Snapshot)
		{
			for (auto& Clone : RequestState.Bank(Index))
			{
				auto Result = Snapshot->TryClone(Clone);
				if (Result != Status::Success)
				{
					return RollbackSlot(Result);
				}
			}
		}
		auto& Binding = RequestState.Binding;
		FRequestTicket Ticket{Binding.Pair, Binding.Requester, Binding.Flow, Generation, Index};
		Slot.InputSnapshot = std::move(InputSnapshot);
		Slot.bTraceReserved = bTrace;
		Slot.CancelTick.reset();
		Detail::Fill(Slot, Submission.Payload);
		Slot.Metadata = {Ticket, Submission.Sequence, Submission.TargetTick, Submission.Route, Submission.Schema};
		Slot.Control.store(RequestWord(Generation, ERequestPhase::Queued), std::memory_order_release);
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
		Tests::RequestBeforePublish.Pause();
#endif
		auto Published = RequestState.Requests.TryPush({Ticket});
		if (Published != Status::Success)
		{
			return RollbackSlot(Published);
		}
		// The server and consumer may already have completed and reused this slot.
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
		Tests::RequestPublished.Pause();
#endif
		Out = Ticket;
		return Published;
	}
	return ReturnCredits(UnavailableReason);
}

static Status CancelRequest(
	const FRequestStateRef& RequestState, FRequestTicket Ticket, std::optional<U64> ControlTick) noexcept
{
	if (!RequestState)
	{
		return Status::NotPrepared;
	}
	auto Slot = FindRequestSlot(RequestState, Ticket);
	if (!Slot)
	{
		return Status::StaleTicket;
	}
	auto ControlWord = Slot->Control.load(std::memory_order_acquire);
	auto CurrentPhase = RequestPhase(ControlWord);
	if (CurrentPhase == ERequestPhase::Free || (ControlWord >> RequestPhaseBits) != Ticket.Generation)
	{
		return Status::StaleTicket;
	}
	if (CurrentPhase == ERequestPhase::Terminal)
	{
		return Status::AlreadyCompleted;
	}
	if (!ControlTick)
	{
		return RequestState->Cancels.TryPush({Ticket});
	}
	if (CurrentPhase != ERequestPhase::Queued && CurrentPhase != ERequestPhase::Owned
		&& CurrentPhase != ERequestPhase::Abandoned)
	{
		return Status::AlreadyCompleted;
	}
	if (!Slot->CancelTick)
	{
		Slot->CancelTick = ControlTick;
	}
	return Status::Success;
}

Status FRequestProducer::TryCancel(FRequestTicket Ticket) noexcept
{
	return CancelRequest(State, Ticket, {});
}

Status FRequestReader::AdmitCancel(const FRequestCancel& Cancel, U64 ControlTick) noexcept
{
	return CancelRequest(State, Cancel.Ticket, ControlTick);
}

Status FRequestReader::CaptureCutoff(FRequestCutoff& Cutoff) const noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	Cutoff.Flow = State->Binding.Flow;
	(void)State->Requests.CaptureCutoff(Cutoff.Requests);
	(void)State->Cancels.CaptureCutoff(Cutoff.Cancels);
	Cutoff.bClosed = Cutoff.Requests.IsClosed();
	return Status::Success;
}

Status FRequestReader::Take(const FRequestCutoff& Cutoff, bool bCancel, FRequestTicket& Out) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (State->Binding.Flow != Cutoff.Flow)
	{
		return Status::StaleCutoff;
	}
	FRequestQueue::FMessage Descriptor;
	auto Result = bCancel ? State->Cancels.TryPopThrough(Cutoff.Cancels, Descriptor)
						  : State->Requests.TryPopThrough(Cutoff.Requests, Descriptor);
	if (Result == Status::Success)
	{
		Out = Descriptor.Header;
	}
	return Result;
}

Status FRequestReader::TryTakeCancelThrough(const FRequestCutoff& Cutoff, FRequestCancel& Out) noexcept
{
	return Take(Cutoff, true, Out.Ticket);
}

Status FRequestReader::TryTakeThrough(const FRequestCutoff& Cutoff, FOwnedRequest& Out) noexcept
{
	FRequestTicket Ticket;
	auto Result = Take(Cutoff, false, Ticket);
	if (Result != Status::Success)
	{
		return Result;
	}
	auto Slot = FindRequestSlot(State, Ticket);
	if (!Slot
		|| !Slot->Transition(Ticket.Generation, ERequestPhase::Queued, ERequestPhase::Owned, std::memory_order_acq_rel))
	{
		return Status::StaleTicket;
	}
	Out.Reset();
	Out.Ticket = Ticket;
	Out.State = State;
	return Result;
}

Status FReplyWriter::Complete(
	FOwnedRequest&& Request, const FRequestCompletion& Completion, ByteView Payload, FSnapshotLease&& Response) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	auto Slot = Request.Current();
	if (!Slot || State.get() != Request.State.get())
	{
		return Status::AlreadyCompleted;
	}
	auto& RequestState = *State;
	if (!Completion.Schema || Completion.Outcome > ERequestOutcome::Expired
		|| Payload.size() > RequestState.Limits.MaxReplyBytes
		|| Response.GetBytes().size() > RequestState.Limits.MaxSnapshotBytes)
	{
		return Status::InvalidPayload;
	}
	if (RequestState.bServerClosed)
	{
		return Status::Closed;
	}
	auto Ticket = Request.Ticket;
	FRequestQueue::FReservation Reservation;
	auto Reserved = RequestState.Replies.PreparePush({Ticket}, Reservation);
	if (Reserved != Status::Success)
	{
		return Reserved;
	}
	auto& Reply = Slot->Reply;
	Reply.Metadata = Slot->Metadata;
	Reply.Completion = Completion;
	if (Completion.Outcome == ERequestOutcome::Completed && Slot->CancelTick)
	{
		Reply.Completion.Outcome = ERequestOutcome::Cancelled;
	}
	Reply.Payload.fill(std::byte{});
	Detail::Fill(Reply, Payload);
	Reply.Snapshot = std::move(Response);
	RequestState.DropInput(Ticket.Slot);
	if (std::exchange(Slot->bTraceReserved, false))
	{
		RequestState.Records.fetch_sub(1, std::memory_order_release);
	}
	Slot->Control.store(RequestWord(Ticket.Generation, ERequestPhase::Terminal), std::memory_order_release);
	// The serialized server owns this lane and reserved reply credits make publication infallible.
	if (RequestState.Replies.PublishPush(Reservation) != Status::Success)
	{
		std::abort();
	}
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
	Tests::ReplyPublished.Pause();
#endif
	Request.Ticket = {};
	Request.State.reset();
	return Reserved;
}

Status FReplyConsumer::TryReceive(FRequestReply& Out) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	FRequestQueue::FMessage Descriptor;
	auto Result = State->Replies.TryPop(Descriptor);
	if (Result != Status::Success)
	{
		return Result;
	}
	auto Slot = FindRequestSlot(State, Descriptor.Header);
	if (!Slot)
	{
		return Status::StaleTicket;
	}
	auto Generation = Descriptor.Header.Generation;
	if (Slot->Control.load(std::memory_order_acquire) != RequestWord(Generation, ERequestPhase::Terminal))
	{
		return Status::AlreadyCompleted;
	}
	FRequestReply Reply = std::move(Slot->Reply);
	Slot->Control.store(RequestWord(Generation, ERequestPhase::Free), std::memory_order_release);
	State->Outstanding.fetch_sub(1, std::memory_order_release);
	Out = std::move(Reply);
	return Result;
}

Status FReplyWriter::DrainAndClose(ERequestOutcome Outcome, U64 Tick) noexcept
{
	if (!State)
	{
		return Status::NotPrepared;
	}
	if (Outcome != ERequestOutcome::Stopped && Outcome != ERequestOutcome::Disconnected)
	{
		return Status::InvalidPayload;
	}
	if (State->bServerClosed)
	{
		return Status::Success;
	}
	RequestClose();
	// The server owns reply publication and all outstanding request views have returned.
	FRequestReader Reader;
	Reader.State = State;
	FRequestCutoff Cutoff;
	(void)Reader.CaptureCutoff(Cutoff);
	FRequestCancel Cancel;
	while (Reader.TryTakeCancelThrough(Cutoff, Cancel) == Status::Success)
	{
		(void)Reader.AdmitCancel(Cancel, Tick);
	}
	FOwnedRequest Request;
	auto FinishRequest = [&] {
		return Complete(std::move(Request), {Tick, {}, Tick, Outcome, Request.GetMetadata().Schema}, {});
	};
	while (Reader.TryTakeThrough(Cutoff, Request) == Status::Success)
	{
		auto Result = FinishRequest();
		if (Result != Status::Success)
		{
			return Result;
		}
	}
	for (auto& Slot : State->Slots)
	{
		auto ControlWord = Slot.Control.load(std::memory_order_acquire);
		auto CurrentPhase = RequestPhase(ControlWord);
		if (CurrentPhase == ERequestPhase::Abandoned || CurrentPhase == ERequestPhase::Owned)
		{
			Slot.Control.store(
				RequestWord(ControlWord >> RequestPhaseBits, ERequestPhase::Owned), std::memory_order_release);
			Request.Ticket = Slot.Metadata.Ticket;
			Request.State = State;
			auto Result = FinishRequest();
			if (Result != Status::Success)
			{
				return Result;
			}
		}
	}
	State->bServerClosed = true;
	State->Replies.Close();
	return Status::Success;
}
}
