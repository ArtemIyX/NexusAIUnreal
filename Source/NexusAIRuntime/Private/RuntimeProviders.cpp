#include "AIRuntime/RuntimeProviders.h"
#include "RuntimeProvidersState.h"

#include <algorithm>
#include <atomic>
#include <limits>

namespace Nexus::AIRuntime
{
namespace
{
std::atomic_uint64_t NextProviderIssuer{1};
std::uint64_t AcquireIssuer() noexcept
{
	auto Value = NextProviderIssuer.load(std::memory_order_relaxed);
	while (Value != UINT64_MAX)
	{
		if (NextProviderIssuer.compare_exchange_weak(Value, Value + 1, std::memory_order_relaxed)) { return Value; }
	}
	return 0;
}
bool Single(std::uint64_t Value) noexcept { return Value != 0 && (Value & (Value - 1)) == 0; }
bool Equal(std::span<const std::byte> Left, std::span<const std::byte> Right) noexcept
{
	return Left.size() == Right.size() && std::equal(Left.begin(), Left.end(), Right.begin());
}
bool TerminalOutcome(EProviderStatus Status) noexcept
{
	switch (Status)
	{
		case EProviderStatus::Ready:
		case EProviderStatus::Unavailable:
		case EProviderStatus::Unsupported:
		case EProviderStatus::StaleRevision:
		case EProviderStatus::Failed:
		case EProviderStatus::Empty: return true;
		default: return false;
	}
}
}
bool FProviderLedgerState::Outstanding() const noexcept
{
	for (std::size_t Index = 0; Index < Tickets.size(); ++Index)
	{
		if (Tickets[Index].State != EProviderSlotState::Free && Tickets[Index].State != EProviderSlotState::Retired) { return true; }
	}
	return false;
}
bool FProviderLedgerState::ValidDescriptor(const FProviderDescriptor& Descriptor, const FProviderDataLease& LocalData) const noexcept
{
	if (Descriptor.Id == 0 || Descriptor.Capabilities == 0 || Descriptor.Units != EProviderUnits::Metres
		|| Descriptor.Mode > EProviderMode::ExternalAsync) { return false; }
	if (Descriptor.Mode == EProviderMode::ExternalAsync)
	{
		return !LocalData && Descriptor.Peer.Source != 0 && Descriptor.Peer.Generation != 0 && Descriptor.Peer.Connection != 0
			&& Descriptor.RequestSchema != 0 && Descriptor.ResultSchema != 0
			&& Descriptor.MaxInFlight != 0 && Descriptor.MaxInFlight <= Config.MaxTicketsPerBinding;
	}
	return Descriptor.Peer == FProviderPeerKey{} && Descriptor.RequestSchema == 0 && Descriptor.ResultSchema == 0 && Descriptor.MaxInFlight == 0;
}
EProviderStatus FProviderLedgerState::PlanData(const FProviderDataLease& Lease, std::uint32_t Releasing, std::uint32_t& Out) const noexcept
{
	if (!Lease) { Out = NoProviderIndex; return EProviderStatus::Ready; }
	std::uint32_t Free = NoProviderIndex;
	for (std::uint32_t Index = 0; Index < Data.size(); ++Index)
	{
		if (Data[Index].References != 0 && Data[Index].Lease.get() == Lease.get()) { Out = Index; return EProviderStatus::Ready; }
		if (Data[Index].References == 0 && Free == NoProviderIndex) { Free = Index; }
	}
	std::uint64_t Available = Config.MaxRetainedDataBytes - RetainedBytes;
	if (Releasing != NoProviderIndex && Data[Releasing].References == 1)
	{
		Available += Data[Releasing].Lease->GetRetainedBytes();
		if (Free == NoProviderIndex) { Free = Releasing; }
	}
	if (Free == NoProviderIndex || Lease->GetRetainedBytes() > Available) { return EProviderStatus::Full; }
	Out = Free;
	return EProviderStatus::Ready;
}
void FProviderLedgerState::AddData(std::uint32_t Index, const FProviderDataLease& Lease) noexcept
{
	if (Index == NoProviderIndex) { return; }
	auto& Entry = Data[Index];
	if (Entry.References == 0) { Entry.Lease = Lease; RetainedBytes += Lease->GetRetainedBytes(); }
	++Entry.References;
}
void FProviderLedgerState::DropData(std::uint32_t Index) noexcept
{
	if (Index == NoProviderIndex) { return; }
	auto& Entry = Data[Index];
	if (--Entry.References == 0) { RetainedBytes -= Entry.Lease->GetRetainedBytes(); Entry.Lease.reset(); }
}
void FProviderLedgerState::FreeTicket(std::uint32_t Index, bool bAdvanceGeneration) noexcept
{
	auto& Slot = Tickets[Index];
	DropData(Slot.Data);
	auto Generation = Slot.Generation;
	if (bAdvanceGeneration && Generation != UINT64_MAX) { ++Generation; }
	Slot = {};
	Slot.Generation = Generation;
	if (bAdvanceGeneration && Generation == UINT64_MAX) { Slot.State = EProviderSlotState::Retired; }
}
void FProviderLedgerState::AbortBinding(std::uint32_t Index) noexcept
{
	auto& Binding = Bindings[Index];
	if (Binding.Reservation != NoProviderIndex) { FreeTicket(Binding.Reservation, false); Binding.Reservation = NoProviderIndex; }
}
void FProviderLedgerState::Terminal(std::uint32_t Index, EProviderStatus Outcome, std::uint64_t Tick) noexcept
{
	auto& Slot = Tickets[Index];
	Slot.State = EProviderSlotState::Terminal;
	Slot.Result = {Outcome, Slot.Key, Slot.Capability, Slot.ResultSchema, Tick, Slot.Expiry, 0};
	if (Slot.Data != NoProviderIndex)
	{
		const auto Revision = Data[Slot.Data].Lease->GetRevision();
		std::copy(Revision.begin(), Revision.end(), Slot.Result.Revision.begin());
		Slot.Result.RevisionBytes = Revision.size();
	}
}
void FProviderLedgerState::RetireBinding(std::uint32_t Index, EProviderStatus Outcome) noexcept
{
	auto& Binding = Bindings[Index];
	AbortBinding(Index);
	const std::uint32_t First = Index * Config.MaxTicketsPerBinding;
	for (std::uint32_t Offset = 0; Offset < Config.MaxTicketsPerBinding; ++Offset)
	{
		if (Tickets[First + Offset].State == EProviderSlotState::Pending) { Terminal(First + Offset, Outcome, OwnerTick); }
	}
	DropData(Binding.Data); Binding.Data = NoProviderIndex; Binding.bActive = false;
	if (Binding.Generation == UINT64_MAX) { Binding.bRetired = true; }
	else { ++Binding.Generation; }
}
std::span<std::byte> FProviderLedgerState::Input(std::uint32_t Index) noexcept
{
	if (Config.MaxInputBytes == 0) { return {}; }
	return {Inputs.data() + static_cast<std::size_t>(Index) * Config.MaxInputBytes, Config.MaxInputBytes};
}
std::span<std::byte> FProviderLedgerState::Output(std::uint32_t Index) noexcept
{
	if (Config.MaxResultBytes == 0) { return {}; }
	return {Results.data() + static_cast<std::size_t>(Index) * Config.MaxResultBytes, Config.MaxResultBytes};
}

FProviderLedger::FProviderLedger() noexcept = default;
FProviderLedger::~FProviderLedger() noexcept { Stop(); }
EProviderStatus FProviderLedger::Measure(const FProviderLedgerConfig& Config, FProviderCapacity& Out) noexcept
{
	if (Config.MaxBindings == 0 || Config.MaxTicketsPerBinding == 0 || Config.MaxRetainedRevisions == 0
		|| Config.DefaultLifetimeTicks == 0 || Config.DefaultLifetimeTicks > Config.MaxLifetimeTicks) { return EProviderStatus::Invalid; }
	const std::uint64_t Count = static_cast<std::uint64_t>(Config.MaxBindings) * Config.MaxTicketsPerBinding;
	if (Count > UINT32_MAX) { return EProviderStatus::CapacityExceeded; }
	const auto Budget = (std::min)(Config.MaxReservedBytes, static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	std::uint64_t Total = 0;
	auto Add = [&](std::uint64_t Number, std::uint64_t Size)
	{
		if (Size != 0 && Number > (Budget - Total) / Size) { return false; }
		Total += Number * Size; return true;
	};
	if (!Add(1, sizeof(FProviderLedgerState)) || !Add(Config.MaxBindings, sizeof(FProviderBindingSlot))
		|| !Add(Count, sizeof(FProviderTicketSlot)) || !Add(Config.MaxRetainedRevisions, sizeof(FProviderRetainedData))
		|| !Add(Count, Config.MaxInputBytes) || !Add(Count, Config.MaxResultBytes) || !Add(1, Config.MaxRetainedDataBytes))
	{
		return EProviderStatus::CapacityExceeded;
	}
	Out = {Total, 4 + (Config.MaxInputBytes != 0 ? 1u : 0u) + (Config.MaxResultBytes != 0 ? 1u : 0u)};
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Prepare(const FProviderLedgerConfig& Config, std::uint64_t InitialIncarnation) noexcept
{
	if (InitialIncarnation != 0 && (InitialIncarnation < NextIncarnation || InitialIncarnation == UINT64_MAX)) { return EProviderStatus::Invalid; }
	if (State && State->Outstanding()) { return EProviderStatus::Busy; }
	FProviderCapacity Capacity;
	const auto Status = Measure(Config, Capacity);
	if (Status != EProviderStatus::Ready) { return Status; }
	const auto Issuer = AcquireIssuer();
	if (Issuer == 0) { return EProviderStatus::IdentityExhausted; }
	auto Candidate = RuntimeSupport::TryMakeUnique<FProviderLedgerState>();
	if (!Candidate) { return EProviderStatus::AllocationFailure; }
	Candidate->Config = Config; Candidate->Capacity = Capacity; Candidate->Issuer = Issuer;
	const auto Count = static_cast<std::size_t>(Config.MaxBindings) * Config.MaxTicketsPerBinding;
	if (!Candidate->Bindings.TryResize(Config.MaxBindings) || !Candidate->Tickets.TryResize(Count)
		|| !Candidate->Data.TryResize(Config.MaxRetainedRevisions)
		|| (Config.MaxInputBytes != 0 && !Candidate->Inputs.TryResize(Count * Config.MaxInputBytes))
		|| (Config.MaxResultBytes != 0 && !Candidate->Results.TryResize(Count * Config.MaxResultBytes)))
	{
		return EProviderStatus::AllocationFailure;
	}
	State.swap(Candidate);
	if (InitialIncarnation != 0) { NextIncarnation = InitialIncarnation; }
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Reset() noexcept
{
	if (State && State->Outstanding()) { return EProviderStatus::Busy; }
	State.reset(); return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Bind(FProviderDescriptor Descriptor, FProviderDataLease LocalData, FProviderBinding& Out) noexcept
{
	if (!State) { return EProviderStatus::Unavailable; }
	if (State->bStopped) { return EProviderStatus::Stopped; }
	if (!State->ValidDescriptor(Descriptor, LocalData)) { return EProviderStatus::Invalid; }
	if (NextIncarnation == UINT64_MAX) { return EProviderStatus::IdentityExhausted; }
	std::uint32_t Free = NoProviderIndex;
	for (std::uint32_t Index = 0; Index < State->Bindings.size(); ++Index)
	{
		const auto& Slot = State->Bindings[Index];
		if (Slot.bActive && Slot.Descriptor.Id == Descriptor.Id) { return EProviderStatus::Invalid; }
		if (!Slot.bActive && !Slot.bRetired && Free == NoProviderIndex) { Free = Index; }
	}
	if (Free == NoProviderIndex) { return EProviderStatus::Full; }
	std::uint32_t Data = NoProviderIndex;
	const auto Status = State->PlanData(LocalData, NoProviderIndex, Data);
	if (Status != EProviderStatus::Ready) { return Status; }
	auto& Slot = State->Bindings[Free];
	Slot.Descriptor = Descriptor; Slot.bActive = true; Slot.Incarnation = NextIncarnation++; Slot.NextSequence = 1; Slot.Data = Data;
	State->AddData(Data, LocalData);
	FProviderBinding Result; Result.Issuer = State->Issuer; Result.Slot = Free; Result.Generation = Slot.Generation; Out = Result;
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Replace(FProviderBinding Binding, FProviderDescriptor Descriptor, FProviderDataLease LocalData, FProviderBinding& Out) noexcept
{
	if (!State || Binding.Issuer != State->Issuer || Binding.Slot >= State->Bindings.size()) { return EProviderStatus::StaleBinding; }
	auto& Slot = State->Bindings[Binding.Slot];
	if (!Slot.bActive || Slot.Generation != Binding.Generation) { return EProviderStatus::StaleBinding; }
	if (!State->ValidDescriptor(Descriptor, LocalData) || Descriptor.Id != Slot.Descriptor.Id) { return EProviderStatus::Invalid; }
	if (NextIncarnation == UINT64_MAX || Slot.Generation == UINT64_MAX) { return EProviderStatus::IdentityExhausted; }
	std::uint32_t Data = NoProviderIndex;
	const auto Status = State->PlanData(LocalData, Slot.Data, Data);
	if (Status != EProviderStatus::Ready) { return Status; }
	// Preserve a canonical caller lease while retiring the old binding's sole data reference.
	State->RetireBinding(Binding.Slot, EProviderStatus::Replaced);
	Slot.Descriptor = Descriptor; Slot.bActive = true; Slot.Incarnation = NextIncarnation++; Slot.NextSequence = 1; Slot.Data = Data;
	State->AddData(Data, LocalData);
	FProviderBinding Result; Result.Issuer = State->Issuer; Result.Slot = Binding.Slot; Result.Generation = Slot.Generation; Out = Result;
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::RemoveBinding(FProviderBinding Binding) noexcept
{
	if (!State || Binding.Issuer != State->Issuer || Binding.Slot >= State->Bindings.size()) { return EProviderStatus::StaleBinding; }
	auto& Slot = State->Bindings[Binding.Slot];
	if (!Slot.bActive || Slot.Generation != Binding.Generation) { return EProviderStatus::StaleBinding; }
	State->RetireBinding(Binding.Slot, EProviderStatus::Replaced); return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::AcquireLocal(FProviderBinding Binding, std::uint64_t Capability, std::uint32_t Schema,
	std::span<const std::byte> Revision, FProviderDataLease& Out) const noexcept
{
	if (!State || Binding.Issuer != State->Issuer || Binding.Slot >= State->Bindings.size()) { return EProviderStatus::StaleBinding; }
	const auto& Slot = State->Bindings[Binding.Slot];
	if (!Slot.bActive || Slot.Generation != Binding.Generation) { return EProviderStatus::StaleBinding; }
	if (Slot.Descriptor.Mode != EProviderMode::LocalImmutable || !Single(Capability)
		|| (Capability & Slot.Descriptor.Capabilities) != Capability) { return EProviderStatus::Unsupported; }
	if (Slot.Data == NoProviderIndex) { return EProviderStatus::Unavailable; }
	const auto& Data = State->Data[Slot.Data].Lease;
	if (Schema != Data->GetSchema()) { return EProviderStatus::Invalid; }
	if (!Equal(Revision, Data->GetRevision())) { return EProviderStatus::StaleRevision; }
	Out = Data; return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Reserve(FProviderBinding Binding, std::uint64_t Tick, const FProviderSubmission& Submission,
	FProviderReservation& OutReservation, FProviderDispatchView& OutDispatch) noexcept
{
	if (!State || Binding.Issuer != State->Issuer || Binding.Slot >= State->Bindings.size()) { return EProviderStatus::StaleBinding; }
	auto& Bound = State->Bindings[Binding.Slot];
	if (!Bound.bActive || Bound.Generation != Binding.Generation) { return EProviderStatus::StaleBinding; }
	if (Tick < State->OwnerTick) { return EProviderStatus::Invalid; }
	if (Bound.Descriptor.Mode != EProviderMode::ExternalAsync || !Single(Submission.Capability)
		|| (Submission.Capability & Bound.Descriptor.Capabilities) != Submission.Capability) { return EProviderStatus::Unsupported; }
	if (Bound.Reservation != NoProviderIndex) { return EProviderStatus::Busy; }
	if (!Submission.Revision || Submission.Schema != Bound.Descriptor.RequestSchema || Submission.Input.size() > State->Config.MaxInputBytes) { return EProviderStatus::Invalid; }
	if (Bound.NextSequence == UINT64_MAX || State->NextNonce == UINT64_MAX) { return EProviderStatus::IdentityExhausted; }
	std::uint64_t Expiry = Submission.ExpiryTick;
	if (Expiry == 0)
	{
		if (State->Config.DefaultLifetimeTicks > UINT64_MAX - Tick) { return EProviderStatus::Invalid; }
		Expiry = Tick + State->Config.DefaultLifetimeTicks;
	}
	if (Expiry < Tick || Expiry - Tick > State->Config.MaxLifetimeTicks) { return EProviderStatus::Invalid; }
	const std::uint32_t First = Binding.Slot * State->Config.MaxTicketsPerBinding;
	std::uint32_t Free = NoProviderIndex; std::uint32_t Used = 0;
	for (std::uint32_t Offset = 0; Offset < State->Config.MaxTicketsPerBinding; ++Offset)
	{
		const auto Index = First + Offset; const auto Status = State->Tickets[Index].State;
		if (Status == EProviderSlotState::Free && Free == NoProviderIndex) { Free = Index; }
		if (Status != EProviderSlotState::Free && Status != EProviderSlotState::Retired) { ++Used; }
	}
	if (Free == NoProviderIndex || Used >= Bound.Descriptor.MaxInFlight) { return EProviderStatus::Full; }
	std::uint32_t Data = NoProviderIndex;
	const auto DataReady = State->PlanData(Submission.Revision, NoProviderIndex, Data);
	if (DataReady != EProviderStatus::Ready) { return DataReady; }
	auto& Slot = State->Tickets[Free];
	Slot.State = EProviderSlotState::Reserved; Slot.Nonce = State->NextNonce++;
	Slot.Key = {Bound.Descriptor.Id, Bound.Incarnation, Bound.NextSequence}; Slot.Peer = Bound.Descriptor.Peer;
	Slot.Capability = Submission.Capability; Slot.RequestSchema = Submission.Schema; Slot.ResultSchema = Bound.Descriptor.ResultSchema;
	Slot.Expiry = Expiry; Slot.InputBytes = static_cast<std::uint32_t>(Submission.Input.size()); Slot.Data = Data;
	State->AddData(Data, Submission.Revision);
	if (!Submission.Input.empty()) { std::copy(Submission.Input.begin(), Submission.Input.end(), State->Input(Free).begin()); }
	Bound.Reservation = Free; State->OwnerTick = Tick;
	FProviderReservation Reservation; Reservation.Issuer = State->Issuer; Reservation.Slot = Free; Reservation.Nonce = Slot.Nonce;
	const auto& Revision = State->Data[Data].Lease;
	OutDispatch = {Slot.Key, Slot.Peer, Slot.Capability, Slot.RequestSchema, Slot.Expiry, Revision->GetRevision(), Revision->GetBytes(),
		State->Input(Free).first(Slot.InputBytes)};
	OutReservation = Reservation;
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Commit(FProviderReservation Reservation, FProviderTicket& Out) noexcept
{
	if (!State || Reservation.Issuer != State->Issuer || Reservation.Slot >= State->Tickets.size()) { return EProviderStatus::StaleTicket; }
	auto& Slot = State->Tickets[Reservation.Slot];
	if (Slot.State != EProviderSlotState::Reserved || Slot.Nonce != Reservation.Nonce) { return EProviderStatus::StaleTicket; }
	auto& Bound = State->Bindings[Reservation.Slot / State->Config.MaxTicketsPerBinding];
	Slot.State = EProviderSlotState::Pending; Bound.Reservation = NoProviderIndex; ++Bound.NextSequence;
	FProviderTicket Ticket; Ticket.Issuer = State->Issuer; Ticket.Slot = Reservation.Slot; Ticket.Generation = Slot.Generation; Out = Ticket;
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Abort(FProviderReservation Reservation) noexcept
{
	if (!State || Reservation.Issuer != State->Issuer || Reservation.Slot >= State->Tickets.size()) { return EProviderStatus::StaleTicket; }
	const auto& Slot = State->Tickets[Reservation.Slot];
	if (Slot.State != EProviderSlotState::Reserved || Slot.Nonce != Reservation.Nonce) { return EProviderStatus::StaleTicket; }
	State->Bindings[Reservation.Slot / State->Config.MaxTicketsPerBinding].Reservation = NoProviderIndex;
	State->FreeTicket(Reservation.Slot, false); return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::AdmitResult(std::uint64_t Tick, FProviderPeerKey Peer, FProviderWireKey Key, std::uint64_t Capability,
	std::uint32_t Schema, std::span<const std::byte> Revision, EProviderStatus Outcome, std::span<const std::byte> Bytes) noexcept
{
	if (!State) { return EProviderStatus::StaleTicket; }
	if (Tick < State->OwnerTick) { return EProviderStatus::Invalid; }
	if (!TerminalOutcome(Outcome) || !Single(Capability) || Bytes.size() > State->Config.MaxResultBytes) { return EProviderStatus::Invalid; }
	for (std::uint32_t Index = 0; Index < State->Tickets.size(); ++Index)
	{
		auto& Slot = State->Tickets[Index];
		if (Slot.State != EProviderSlotState::Pending || Slot.Key != Key) { continue; }
		if (Slot.Peer != Peer || Slot.Capability != Capability || Slot.ResultSchema != Schema) { return EProviderStatus::Invalid; }
		if (!Equal(Revision, State->Data[Slot.Data].Lease->GetRevision())) { return EProviderStatus::StaleRevision; }
		State->OwnerTick = Tick;
		if (Tick > Slot.Expiry) { State->Terminal(Index, EProviderStatus::Expired, Tick); return EProviderStatus::Expired; }
		State->Terminal(Index, Outcome, Tick);
		if (!Bytes.empty()) { std::copy(Bytes.begin(), Bytes.end(), State->Output(Index).begin()); }
		Slot.Result.ResultBytes = static_cast<std::uint32_t>(Bytes.size());
		return EProviderStatus::Ready;
	}
	return EProviderStatus::StaleTicket;
}
EProviderStatus FProviderLedger::RequestCancel(FProviderTicket Ticket, std::uint64_t Tick) noexcept
{
	if (!State || Ticket.Issuer != State->Issuer || Ticket.Slot >= State->Tickets.size()) { return EProviderStatus::StaleTicket; }
	auto& Slot = State->Tickets[Ticket.Slot];
	if (Slot.Generation != Ticket.Generation || Slot.State != EProviderSlotState::Pending) { return EProviderStatus::StaleTicket; }
	if (Tick < State->OwnerTick) { return EProviderStatus::Invalid; }
	State->OwnerTick = Tick;
	State->Terminal(Ticket.Slot, Tick > Slot.Expiry ? EProviderStatus::Expired : EProviderStatus::Cancelled, Tick);
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Tick(std::uint64_t Tick) noexcept
{
	if (!State) { return EProviderStatus::Unavailable; }
	if (Tick < State->OwnerTick) { return EProviderStatus::Invalid; }
	State->OwnerTick = Tick;
	for (std::uint32_t Index = 0; Index < State->Tickets.size(); ++Index)
	{
		if (State->Tickets[Index].State == EProviderSlotState::Pending && Tick > State->Tickets[Index].Expiry) { State->Terminal(Index, EProviderStatus::Expired, Tick); }
	}
	return EProviderStatus::Ready;
}
EProviderStatus FProviderLedger::Poll(FProviderTicket Ticket, std::span<std::byte> Bytes, FProviderResult& Out) noexcept
{
	if (!State || Ticket.Issuer != State->Issuer || Ticket.Slot >= State->Tickets.size()) { return EProviderStatus::StaleTicket; }
	auto& Slot = State->Tickets[Ticket.Slot];
	if (Slot.Generation != Ticket.Generation || (Slot.State != EProviderSlotState::Pending && Slot.State != EProviderSlotState::Terminal)) { return EProviderStatus::StaleTicket; }
	if (Slot.State == EProviderSlotState::Pending) { return EProviderStatus::Pending; }
	if (Bytes.size() < Slot.Result.ResultBytes) { return EProviderStatus::CapacityExceeded; }
	if (Slot.Result.ResultBytes != 0) { std::copy_n(State->Output(Ticket.Slot).begin(), Slot.Result.ResultBytes, Bytes.begin()); }
	Out = Slot.Result; State->FreeTicket(Ticket.Slot, true); return EProviderStatus::Ready;
}
void FProviderLedger::Stop() noexcept
{
	if (!State || State->bStopped) { return; }
	State->bStopped = true;
	for (std::uint32_t Index = 0; Index < State->Bindings.size(); ++Index)
	{
		if (State->Bindings[Index].bActive) { State->RetireBinding(Index, EProviderStatus::Stopped); }
	}
}
FProviderCapacity FProviderLedger::ReadCapacity() const noexcept { return State ? State->Capacity : FProviderCapacity{}; }
}
