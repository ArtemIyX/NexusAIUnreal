#include "AITransport/RequestPorts.h"
#include "RequestState.h"

#include <algorithm>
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
FRequestPublicationSeam RequestBeforePublish;
FRequestPublicationSeam RequestPublished;
FRequestPublicationSeam ReplyPublished;
namespace RequestTestHooks
{
void ArmBeforePublish() noexcept
{
	RequestBeforePublish.Release.store(false, std::memory_order_relaxed);
	RequestBeforePublish.Reached.store(false, std::memory_order_relaxed);
	RequestBeforePublish.Enabled.store(true, std::memory_order_release);
}
bool BeforePublishReached() noexcept
{
	return RequestBeforePublish.Reached.load(std::memory_order_acquire);
}
bool AwaitBeforePublish(std::uint32_t MaxYields) noexcept
{
	for (std::uint32_t Attempt = 0; Attempt < MaxYields; ++Attempt)
	{
		if (BeforePublishReached())
		{
			return true;
		}
		std::this_thread::yield();
	}
	return BeforePublishReached();
}
void ReleaseBeforePublish() noexcept
{
	RequestBeforePublish.Enabled.store(false, std::memory_order_release);
	RequestBeforePublish.Release.store(true, std::memory_order_release);
	RequestBeforePublish.Release.notify_all();
}
}
}
#endif
FAdmissionCredit::~FAdmissionCredit() noexcept { Reset(); }
FAdmissionCredit::FAdmissionCredit(FAdmissionCredit&& Other) noexcept : State(std::move(Other.State)) {}
FAdmissionCredit& FAdmissionCredit::operator=(FAdmissionCredit&& Other) noexcept
{
	if (this != &Other)
	{
		Reset();
		State = std::move(Other.State);
	}
	return *this;
}
void FAdmissionCredit::Reset() noexcept
{
	if (State)
	{
		State->Records.fetch_sub(1, std::memory_order_release);
		State.reset();
	}
}

FOwnedRequest::~FOwnedRequest() noexcept { Reset(); }
FOwnedRequest::FOwnedRequest(FOwnedRequest&& Other) noexcept
	: State(std::move(Other.State)), Ticket(std::exchange(Other.Ticket, {})) {}
FOwnedRequest& FOwnedRequest::operator=(FOwnedRequest&& Other) noexcept
{
	if (this != &Other)
	{
		Reset();
		State = std::move(Other.State);
		Ticket = std::exchange(Other.Ticket, {});
	}
	return *this;
}
void FOwnedRequest::Reset() noexcept
{
	if (State && MatchesTicket(*State, Ticket))
	{
		std::uint64_t Expected = RequestWord(Ticket.Generation, ERequestPhase::Owned);
		static_cast<void>(State->Slots[Ticket.Slot].Control.compare_exchange_strong(Expected,
			RequestWord(Ticket.Generation, ERequestPhase::Abandoned), std::memory_order_release, std::memory_order_relaxed));
	}
	State.reset();
	Ticket = {};
}
bool FOwnedRequest::IsValid() const noexcept
{
	return State && MatchesTicket(*State, Ticket)
		&& State->Slots[Ticket.Slot].Control.load(std::memory_order_acquire) == RequestWord(Ticket.Generation, ERequestPhase::Owned);
}
FRequestMetadata FOwnedRequest::GetMetadata() const noexcept { return IsValid() ? State->Slots[Ticket.Slot].Metadata : FRequestMetadata{}; }
std::span<const std::byte> FOwnedRequest::GetPayload() const noexcept
{
	return IsValid() ? std::span{State->Slots[Ticket.Slot].Payload}.first(State->Slots[Ticket.Slot].PayloadBytes) : std::span<const std::byte>{};
}
bool FOwnedRequest::HasSnapshot() const noexcept { return IsValid() && State->Slots[Ticket.Slot].InputSnapshot.IsValid(); }
FSnapshotKey FOwnedRequest::GetSnapshotKey() const noexcept { return HasSnapshot() ? State->Slots[Ticket.Slot].InputSnapshot.GetKey() : FSnapshotKey{}; }
std::uint32_t FOwnedRequest::GetSnapshotSchema() const noexcept { return HasSnapshot() ? State->Slots[Ticket.Slot].InputSnapshot.GetSchema() : 0; }
std::span<const std::byte> FOwnedRequest::GetSnapshotBytes() const noexcept
{
	return HasSnapshot() ? State->Slots[Ticket.Slot].InputSnapshot.GetBytes() : std::span<const std::byte>{};
}
ETransportStatus FOwnedRequest::GetSnapshotView(FRequestSnapshotView& Out) const noexcept
{
	if (!IsValid())
	{
		return ETransportStatus::StaleTicket;
	}
	Out = {HasSnapshot(), GetSnapshotKey(), GetSnapshotSchema(), GetSnapshotBytes()};
	return ETransportStatus::Success;
}
std::uint32_t FOwnedRequest::GetSnapshotCloneBudget() const noexcept
{
	return IsValid() ? State->Limits.InputSnapshotClones : 0;
}
ETransportStatus FOwnedRequest::CloneSnapshot(FSnapshotLease& Out) const noexcept
{
	if (!HasSnapshot())
	{
		return ETransportStatus::Empty;
	}
	FRequestSlot& Slot = State->Slots[Ticket.Slot];
	if (Slot.SnapshotClonesTaken == State->Limits.InputSnapshotClones)
	{
		return ETransportStatus::CloneBudgetExhausted;
	}
	const std::size_t Index = static_cast<std::size_t>(Ticket.Slot) * State->Limits.InputSnapshotClones
		+ Slot.SnapshotClonesTaken;
	Out = std::move(State->SnapshotClones[Index]);
	++Slot.SnapshotClonesTaken;
	return ETransportStatus::Success;
}
std::optional<std::uint64_t> FOwnedRequest::GetCancelAdmissionTick() const noexcept
{
	return IsValid() ? State->Slots[Ticket.Slot].CancelTick : std::optional<std::uint64_t>{};
}
FAdmissionCredit FOwnedRequest::TakeAdmissionCredit() noexcept
{
	FAdmissionCredit Credit;
	if (IsValid() && State->Slots[Ticket.Slot].bTraceReserved)
	{
		State->Slots[Ticket.Slot].bTraceReserved = false;
		Credit.State = State;
	}
	return Credit;
}
FRequestBinding FRequestProducer::GetBinding() const noexcept { return State ? State->Binding : FRequestBinding{}; }
FRequestLimits FRequestProducer::GetLimits() const noexcept { return State ? State->Limits : FRequestLimits{}; }
FRequestBinding FReplyConsumer::GetBinding() const noexcept { return State ? State->Binding : FRequestBinding{}; }
FRequestLimits FReplyConsumer::GetLimits() const noexcept { return State ? State->Limits : FRequestLimits{}; }
bool FRequestProducer::HasIssuedRequests() const noexcept
{
	if (State)
	{
		for (const FRequestSlot& Slot : State->Slots)
		{
			if ((Slot.Control.load(std::memory_order_acquire) >> RequestPhaseBits) != 0)
			{
				return true;
			}
		}
	}
	return false;
}
bool FRequestProducer::IsClosed() const noexcept
{
	if (!State || State->bServerClosed.load(std::memory_order_acquire))
	{
		return true;
	}
	FChannelCutoff Ingress;
	static_cast<void>(State->Requests.CaptureCutoff(Ingress));
	return Ingress.IsClosed();
}
void FRequestProducer::RequestClose() noexcept { if (State) { CloseRequestIngress(*State); } }
ETransportStatus FRequestProducer::TryRequest(const FRequestSubmission& Submission,
	const FSnapshotLease* Snapshot, FRequestTicket& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Submission.Sequence == 0 || Submission.Schema == 0 || Submission.Payload.size() > State->Limits.MaxRequestBytes
		|| (Snapshot != nullptr && (!Snapshot->IsValid() || Snapshot->GetBytes().size() > State->Limits.MaxSnapshotBytes)))
	{
		return ETransportStatus::InvalidPayload;
	}
	FChannelCutoff Ingress;
	static_cast<void>(State->Requests.CaptureCutoff(Ingress));
	if (Ingress.IsClosed())
	{
		return ETransportStatus::Closed;
	}
	if (!ReserveRequestCredit(State->Outstanding, State->Limits.MaxOutstanding))
	{
		return ETransportStatus::RequestCapacity;
	}
	const bool bTrace = State->Limits.TraceRecords != 0;
	if (bTrace && !ReserveRequestCredit(State->Records, State->Limits.TraceRecords))
	{
		State->Outstanding.fetch_sub(1, std::memory_order_release);
		return ETransportStatus::RecordingFull;
	}
	const auto RollbackCredits = [&]()
	{
		if (bTrace)
		{
			State->Records.fetch_sub(1, std::memory_order_release);
		}
		State->Outstanding.fetch_sub(1, std::memory_order_release);
	};
	FSnapshotLease InputSnapshot;
	if (Snapshot != nullptr)
	{
		const ETransportStatus Cloned = Snapshot->TryClone(InputSnapshot);
		if (Cloned != ETransportStatus::Success)
		{
			RollbackCredits();
			return Cloned;
		}
	}
	std::size_t Index = 0;
	std::uint64_t Generation = 0;
	bool bExhausted = false;
	for (; Index < State->Slots.size(); ++Index)
	{
		auto& Slot = State->Slots[Index];
		std::uint64_t Expected = Slot.Control.load(std::memory_order_acquire);
		if (RequestPhase(Expected) != ERequestPhase::Free)
		{
			continue;
		}
		Generation = Expected >> RequestPhaseBits;
		if (Generation == MaxRequestGeneration)
		{
			bExhausted = true;
			continue;
		}
		++Generation;
		if (Slot.Control.compare_exchange_strong(Expected, RequestWord(Generation, ERequestPhase::Reserved),
			std::memory_order_acq_rel, std::memory_order_acquire))
		{
			break;
		}
	}
	if (Index == State->Slots.size())
	{
		RollbackCredits();
		return bExhausted ? ETransportStatus::IdentityExhausted : ETransportStatus::RequestCapacity;
	}
	const FRequestTicket Ticket{State->Binding.Pair, State->Binding.Requester, State->Binding.Flow, Generation,
		static_cast<std::uint32_t>(Index)};
	FRequestSlot& Slot = State->Slots[Index];
	Slot.SnapshotClonesTaken = 0;
	if (Snapshot != nullptr)
	{
		const std::size_t Offset = Index * State->Limits.InputSnapshotClones;
		for (std::size_t Clone = 0; Clone < State->Limits.InputSnapshotClones; ++Clone)
		{
			const auto Reserved = Snapshot->TryClone(State->SnapshotClones[Offset + Clone]);
			if (Reserved != ETransportStatus::Success)
			{
				ClearRequestCloneBank(*State, Index);
				Slot.Control.store(RequestWord(Generation, ERequestPhase::Free), std::memory_order_release);
				RollbackCredits();
				return Reserved;
			}
		}
	}
	Slot.Metadata = {Ticket, Submission.Sequence, Submission.TargetTick, Submission.Route, Submission.Schema};
	Slot.PayloadBytes = static_cast<std::uint32_t>(Submission.Payload.size());
	std::ranges::copy(Submission.Payload, Slot.Payload.begin());
	Slot.InputSnapshot = std::move(InputSnapshot);
	Slot.CancelTick.reset();
	Slot.bTraceReserved = bTrace;
	Slot.Control.store(RequestWord(Generation, ERequestPhase::Queued), std::memory_order_release);
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
	Tests::RequestBeforePublish.Pause();
#endif
	const ETransportStatus Published = State->Requests.TryPush({Ticket});
	if (Published != ETransportStatus::Success)
	{
		Slot.InputSnapshot.Reset();
		ClearRequestCloneBank(*State, Index);
		Slot.bTraceReserved = false;
		Slot.Control.store(RequestWord(Generation, ERequestPhase::Free), std::memory_order_release);
		RollbackCredits();
		return Published;
	}
	// The server and consumer may already have completed and reused this slot.
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
	Tests::RequestPublished.Pause();
#endif
	Out = Ticket;
	return ETransportStatus::Success;
}
ETransportStatus FRequestProducer::TryCancel(FRequestTicket Ticket) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (!MatchesTicket(*State, Ticket))
	{
		return ETransportStatus::StaleTicket;
	}
	const std::uint64_t Word = State->Slots[Ticket.Slot].Control.load(std::memory_order_acquire);
	if ((Word >> RequestPhaseBits) != Ticket.Generation || RequestPhase(Word) == ERequestPhase::Free)
	{
		return ETransportStatus::StaleTicket;
	}
	if (RequestPhase(Word) == ERequestPhase::Terminal)
	{
		return ETransportStatus::AlreadyCompleted;
	}
	return State->Cancels.TryPush({Ticket});
}
FRequestBinding FRequestReader::GetBinding() const noexcept { return State ? State->Binding : FRequestBinding{}; }
FRequestLimits FRequestReader::GetLimits() const noexcept { return State ? State->Limits : FRequestLimits{}; }
ETransportStatus FRequestReader::CaptureCutoff(FRequestCutoff& Out) const noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	FRequestCutoff Candidate;
	static_cast<void>(State->Requests.CaptureCutoff(Candidate.Requests));
	static_cast<void>(State->Cancels.CaptureCutoff(Candidate.Cancels));
	Candidate.Flow = State->Binding.Flow;
	Candidate.bClosed = Candidate.Requests.IsClosed();
	Out = Candidate;
	return ETransportStatus::Success;
}
ETransportStatus FRequestReader::TryTakeThrough(const FRequestCutoff& Cutoff, FOwnedRequest& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Cutoff.Flow != State->Binding.Flow)
	{
		return ETransportStatus::StaleCutoff;
	}
	FRequestQueue::FMessage Descriptor;
	const auto Taken = State->Requests.TryPopThrough(Cutoff.Requests, Descriptor);
	if (Taken != ETransportStatus::Success)
	{
		return Taken;
	}
	const auto Ticket = Descriptor.Header;
	if (!MatchesTicket(*State, Ticket))
	{
		return ETransportStatus::StaleTicket;
	}
	auto& Slot = State->Slots[Ticket.Slot];
	std::uint64_t Expected = RequestWord(Ticket.Generation, ERequestPhase::Queued);
	if (!Slot.Control.compare_exchange_strong(Expected, RequestWord(Ticket.Generation, ERequestPhase::Owned),
		std::memory_order_acq_rel, std::memory_order_acquire))
	{
		return ETransportStatus::StaleTicket;
	}
	FOwnedRequest Candidate;
	Candidate.State = State;
	Candidate.Ticket = Ticket;
	Out = std::move(Candidate);
	return ETransportStatus::Success;
}
ETransportStatus FRequestReader::TryTakeCancelThrough(const FRequestCutoff& Cutoff, FRequestCancel& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Cutoff.Flow != State->Binding.Flow)
	{
		return ETransportStatus::StaleCutoff;
	}
	FRequestQueue::FMessage Descriptor;
	const auto Status = State->Cancels.TryPopThrough(Cutoff.Cancels, Descriptor);
	if (Status == ETransportStatus::Success)
	{
		Out = {Descriptor.Header};
	}
	return Status;
}
ETransportStatus FRequestReader::AdmitCancel(const FRequestCancel& Cancel, std::uint64_t ControlTick) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	const auto Ticket = Cancel.Ticket;
	if (!MatchesTicket(*State, Ticket))
	{
		return ETransportStatus::StaleTicket;
	}
	auto& Slot = State->Slots[Ticket.Slot];
	const auto Word = Slot.Control.load(std::memory_order_acquire);
	if ((Word >> RequestPhaseBits) != Ticket.Generation || RequestPhase(Word) == ERequestPhase::Free)
	{
		return ETransportStatus::StaleTicket;
	}
	if (RequestPhase(Word) != ERequestPhase::Queued && RequestPhase(Word) != ERequestPhase::Owned
		&& RequestPhase(Word) != ERequestPhase::Abandoned)
	{
		return ETransportStatus::AlreadyCompleted;
	}
	if (!Slot.CancelTick)
	{
		Slot.CancelTick = ControlTick;
	}
	return ETransportStatus::Success;
}
FRequestBinding FReplyWriter::GetBinding() const noexcept { return State ? State->Binding : FRequestBinding{}; }
FRequestLimits FReplyWriter::GetLimits() const noexcept { return State ? State->Limits : FRequestLimits{}; }
void FReplyWriter::RequestClose() noexcept { if (State) { CloseRequestIngress(*State); } }
ETransportStatus FReplyWriter::Complete(FOwnedRequest&& Request, const FRequestCompletion& Completion,
	std::span<const std::byte> Payload, FSnapshotLease&& Response) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Request.State.get() != State.get() || !Request.IsValid())
	{
		return ETransportStatus::AlreadyCompleted;
	}
	if (Payload.size() > State->Limits.MaxReplyBytes || Completion.Schema == 0
		|| Completion.Outcome > ERequestOutcome::Expired
		|| (Response.IsValid() && Response.GetBytes().size() > State->Limits.MaxSnapshotBytes))
	{
		return ETransportStatus::InvalidPayload;
	}
	if (State->bServerClosed)
	{
		return ETransportStatus::Closed;
	}
	const FRequestTicket Ticket = Request.Ticket;
	FRequestQueue::FReservation Reservation;
	const auto Reserved = State->Replies.PreparePush({Ticket}, Reservation);
	if (Reserved != ETransportStatus::Success)
	{
		return Reserved;
	}
	FRequestSlot& Slot = State->Slots[Ticket.Slot];
	FRequestReply Reply;
	Reply.Metadata = Slot.Metadata;
	Reply.Completion = Completion;
	if (Slot.CancelTick && Reply.Completion.Outcome == ERequestOutcome::Completed)
	{
		Reply.Completion.Outcome = ERequestOutcome::Cancelled;
	}
	Reply.PayloadBytes = static_cast<std::uint32_t>(Payload.size());
	std::ranges::copy(Payload, Reply.Payload.begin());
	Reply.Snapshot = std::move(Response);
	Slot.InputSnapshot.Reset();
	ClearRequestCloneBank(*State, Ticket.Slot);
	Slot.Reply = std::move(Reply);
	if (Slot.bTraceReserved)
	{
		Slot.bTraceReserved = false;
		State->Records.fetch_sub(1, std::memory_order_release);
	}
	Slot.Control.store(RequestWord(Ticket.Generation, ERequestPhase::Terminal), std::memory_order_release);
	// Only the serialized server owns this lane. Reserved reply credits make publication infallible.
	if (State->Replies.PublishPush(Reservation) != ETransportStatus::Success)
	{
		std::abort();
	}
#if defined(NEXUS_TRANSPORT_TEST_SEAMS)
	Tests::ReplyPublished.Pause();
#endif
	Request.State.reset();
	Request.Ticket = {};
	return ETransportStatus::Success;
}
ETransportStatus FReplyConsumer::TryReceive(FRequestReply& Out) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	FRequestQueue::FMessage Descriptor;
	const auto Status = State->Replies.TryPop(Descriptor);
	if (Status != ETransportStatus::Success)
	{
		return Status;
	}
	const auto Ticket = Descriptor.Header;
	if (!MatchesTicket(*State, Ticket))
	{
		return ETransportStatus::StaleTicket;
	}
	auto& Slot = State->Slots[Ticket.Slot];
	if (Slot.Control.load(std::memory_order_acquire) != RequestWord(Ticket.Generation, ERequestPhase::Terminal))
	{
		return ETransportStatus::AlreadyCompleted;
	}
	FRequestReply Reply = std::move(Slot.Reply);
	Slot.Control.store(RequestWord(Ticket.Generation, ERequestPhase::Free), std::memory_order_release);
	State->Outstanding.fetch_sub(1, std::memory_order_release);
	Out = std::move(Reply);
	return ETransportStatus::Success;
}
ETransportStatus FReplyWriter::DrainAndClose(ERequestOutcome Outcome, std::uint64_t Tick) noexcept
{
	if (!State)
	{
		return ETransportStatus::NotPrepared;
	}
	if (Outcome != ERequestOutcome::Stopped && Outcome != ERequestOutcome::Disconnected)
	{
		return ETransportStatus::InvalidPayload;
	}
	if (State->bServerClosed)
	{
		return ETransportStatus::Success;
	}
	CloseRequestIngress(*State);
	// No external role publishes replies. Already owned views must be quiescent at this owner boundary.
	FRequestReader Reader;
	Reader.State = State;
	FRequestCutoff Cutoff;
	static_cast<void>(Reader.CaptureCutoff(Cutoff));
	FRequestCancel Cancel;
	while (Reader.TryTakeCancelThrough(Cutoff, Cancel) == ETransportStatus::Success)
	{
		static_cast<void>(Reader.AdmitCancel(Cancel, Tick));
	}
	FOwnedRequest Owned;
	while (Reader.TryTakeThrough(Cutoff, Owned) == ETransportStatus::Success)
	{
		const FRequestCompletion Completion{Tick, {}, Tick, Outcome, Owned.GetMetadata().Schema};
		const auto Status = Complete(std::move(Owned), Completion, {});
		if (Status != ETransportStatus::Success)
		{
			return Status;
		}
	}
	for (std::size_t Index = 0; Index < State->Slots.size(); ++Index)
	{
		auto& Slot = State->Slots[Index];
		const auto Word = Slot.Control.load(std::memory_order_acquire);
		const auto Phase = RequestPhase(Word);
		if (Phase != ERequestPhase::Owned && Phase != ERequestPhase::Abandoned)
		{
			continue;
		}
		Slot.Control.store(RequestWord(Word >> RequestPhaseBits, ERequestPhase::Owned), std::memory_order_release);
		Owned.State = State;
		Owned.Ticket = Slot.Metadata.Ticket;
		const FRequestCompletion Completion{Tick, {}, Tick, Outcome, Slot.Metadata.Schema};
		const auto Status = Complete(std::move(Owned), Completion, {});
		if (Status != ETransportStatus::Success)
		{
			return Status;
		}
	}
	State->bServerClosed = true;
	State->Replies.Close();
	return ETransportStatus::Success;
}
}
