#include "AIRuntime/UtilityClientSession.h"
#include "UtilityClientState.h"

namespace Nexus::Utility
{
namespace
{
std::atomic_uint64_t NextUtilityClientIdentity{1};
constexpr std::uint64_t MaxGeneration = std::numeric_limits<std::uint64_t>::max() >> 1;

std::uint64_t AcquireIdentity() noexcept
{
	std::uint64_t Candidate = NextUtilityClientIdentity.load(std::memory_order_relaxed);
	while (Candidate != std::numeric_limits<std::uint64_t>::max())
	{
		if (NextUtilityClientIdentity.compare_exchange_weak(Candidate, Candidate + 1, std::memory_order_relaxed))
		{
			return Candidate;
		}
	}
	return 0;
}

bool AddBytes(std::uint64_t Count, std::uint64_t Size, std::uint64_t& Total) noexcept
{
	if (Count != 0 && Size > (std::numeric_limits<std::uint64_t>::max() - Total) / Count)
	{
		return false;
	}
	Total += Count * Size;
	return true;
}
}

FUtilityClientSession::FUtilityClientSession() noexcept : Identity(AcquireIdentity()) {}
FUtilityClientSession::~FUtilityClientSession() noexcept = default;

FUtilityClientResult FUtilityClientSession::Measure(const FUtilityClientConfig& Config, std::uint64_t& OutBytes) noexcept
{
	if (Config.MaxAgents > MaxUtilityClientAgents || Config.MaxPending < 4 || Config.MaxPending > 4096
		|| Config.MaxOutbox > 4096 || Config.MaxCaptures > Config.MaxAgents || Config.MaxCaptures > 64)
	{
		return {EUtilityClientStatus::InvalidConfiguration};
	}
	std::uint64_t ProfileBytes = 0;
	const auto ProfileStatus = AIRuntime::FUtilityCatalogState::Measure(Config.Profiles, ProfileBytes);
	if (ProfileStatus != AIRuntime::EUtilityPublicationStatus::Ready)
	{
		return UtilityClientPublication(ProfileStatus);
	}
	std::uint64_t Bytes = sizeof(FUtilityClientSession) + sizeof(FUtilityClientState);
	if (!AddBytes(Config.MaxAgents, sizeof(FUtilityClientAgent), Bytes)
		|| !AddBytes(Config.MaxOutbox, sizeof(FUtilityClientCommand), Bytes)
		|| !AddBytes(Config.MaxPending, sizeof(FUtilityClientPending), Bytes)
		|| !AddBytes(Config.MaxCaptures, sizeof(FUtilityClientCapture), Bytes)
		|| !AddBytes(1, AIRuntime::UtilityProtocolMaxProfileBytes, Bytes)
		|| !AddBytes(1, ProfileBytes, Bytes) || Bytes > Config.MaxReservedBytes)
	{
		return {EUtilityClientStatus::Full};
	}
	OutBytes = Bytes;
	return {};
}

FUtilityClientResult FUtilityClientSession::Prepare(const FUtilityClientConfig& Config, FUtilityClientPorts&& Ports,
	AIRuntime::FUtilityRevisionPublisher&& Publisher) noexcept
{
	FUtilityClientGate Lock(Gate);
	if (!Lock)
	{
		return {EUtilityClientStatus::Busy};
	}
	if (State && !State->bClosed && !CloseRequested.load(std::memory_order_acquire))
	{
		return {EUtilityClientStatus::Busy};
	}
	std::uint64_t Bytes = 0;
	const FUtilityClientResult Measured = Measure(Config, Bytes);
	if (Measured.Status != EUtilityClientStatus::Ready)
	{
		return Measured;
	}
	const AITransport::FRequestBinding Binding = Ports.Requests.GetBinding();
	if (Identity == 0 || Binding.Flow == 0 || Binding.Pair.Registry == 0 || Binding.Pair.Generation == 0
		|| Binding.Requester.Id == 0 || Binding.Requester.Generation == 0 || Binding.Responder.Id == 0
		|| Binding.Responder.Generation == 0 || Binding.Requester.Registry != Binding.Pair.Registry
		|| Binding.Responder.Registry != Binding.Pair.Registry)
	{
		return {EUtilityClientStatus::InvalidInput};
	}
	AITransport::FProducerPortDescription Description;
	const auto RequestLimits = Ports.Requests.GetLimits();
	const auto ReplyLimits = Ports.Replies.GetLimits();
	const std::size_t RequiredReply = Config.MaxCaptures == 0 ? AIRuntime::UtilityProtocolReplyBytes
		: AIRuntime::UtilityCaptureReplyHeaderBytes + AIRuntime::MaxUtilityCaptureChunkBytes;
	if (Ports.Replies.GetBinding() != Binding || Ports.Snapshots.Describe(Description) != AITransport::ETransportStatus::Success
		|| Description.Pair != Binding.Pair || Description.Source != Binding.Requester || Description.Destination != Binding.Responder
		|| !Description.bSnapshotsEnabled || Description.Snapshots.MaxBytes < AIRuntime::UtilityProtocolMaxProfileBytes
		|| Description.Snapshots.Slots < 2 || Description.Snapshots.MaxLeases < 2
		|| RequestLimits.MaxRequestBytes < AITransport::MaxInlinePayloadBytes || RequestLimits.MaxReplyBytes < RequiredReply
		|| ReplyLimits.MaxReplyBytes != RequestLimits.MaxReplyBytes
		|| RequestLimits.MaxSnapshotBytes < AIRuntime::UtilityProtocolMaxProfileBytes)
	{
		return {EUtilityClientStatus::InvalidConfiguration};
	}
	AIRuntime::FUtilityRevisionKey ProbeKey;
	const auto PublisherStatus = Publisher.TryPublish({}, ProbeKey);
	if (PublisherStatus != AIRuntime::EUtilityPublicationStatus::InvalidProfile)
	{
		return UtilityClientPublication(PublisherStatus);
	}
	auto Candidate = RuntimeSupport::TryMakeUnique<FUtilityClientState>();
	if (!Candidate || !Candidate->Agents.TryResize(Config.MaxAgents) || !Candidate->Outbox.TryResize(Config.MaxOutbox)
		|| !Candidate->Pending.TryResize(Config.MaxPending) || !Candidate->Captures.TryResize(Config.MaxCaptures)
		|| !Candidate->SnapshotScratch.TryResize(AIRuntime::UtilityProtocolMaxProfileBytes))
	{
		return {EUtilityClientStatus::AllocationFailure};
	}
	const auto Prepared = AIRuntime::FUtilityCatalogState::Prepare(Config.Profiles, Candidate->Profiles);
	if (Prepared != AIRuntime::EUtilityPublicationStatus::Ready)
	{
		return UtilityClientPublication(Prepared);
	}
	Candidate->Config = Config;
	Candidate->Identity = Identity;
	Candidate->Binding = Binding;
	Candidate->Mailboxes = Mailboxes.data();
	Candidate->CloseRequested = &CloseRequested;
	Candidate->Ports = std::move(Ports);
	Candidate->Publisher = std::move(Publisher);
	for (auto& Mailbox : Mailboxes)
	{
		Mailbox.store(0, std::memory_order_release);
	}
	State = std::move(Candidate);
	CloseRequested.store(false, std::memory_order_release);
	return {};
}

bool FUtilityClientState::Valid(FUtilityClientToken Token) const noexcept
{
	return Token.Session == Identity && Token.Slot < Agents.size() && Agents[Token.Slot].bUsed
		&& Token.Generation != 0 && Agents[Token.Slot].Generation == Token.Generation;
}
bool FUtilityClientState::Retiring(std::uint32_t Slot) const noexcept
{
	return (Mailboxes[Slot].load(std::memory_order_acquire) & 1) != 0;
}
std::uint32_t FUtilityClientState::PendingCount() const noexcept
{
	std::uint32_t Count = 0;
	for (const auto& Item : Pending)
	{
		Count += Item.bUsed ? 1 : 0;
	}
	return Count;
}
FUtilityClientCapture* FUtilityClientState::Capture(std::uint32_t Slot) noexcept
{
	for (auto& Item : Captures)
	{
		if (Item.bUsed && Item.AgentSlot == Slot && Item.AgentGeneration == Agents[Slot].Generation)
		{
			return &Item;
		}
	}
	return nullptr;
}
const FUtilityClientCapture* FUtilityClientState::Capture(std::uint32_t Slot) const noexcept
{
	return const_cast<FUtilityClientState*>(this)->Capture(Slot);
}
FUtilityClientResult FUtilityClientState::CacheProfile(const FUtilityRuntimeProfileLease& Profile,
	AIRuntime::FUtilityCatalogTransaction& Out) noexcept
{
	return UtilityClientPublication(AIRuntime::FUtilityCatalogState::BeginPublish(Profiles, Profile, Out));
}

FUtilityClientResult FUtilityClientSession::TryRegister(FUtilityClientRegistration Registration, FUtilityClientToken& Out) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (State->bClosed) { return {EUtilityClientStatus::Closed}; }
	if (!Registration.Profile || Registration.Bindings.size() > AIRuntime::UtilityProtocolMaxFacts)
	{
		return {EUtilityClientStatus::InvalidInput};
	}
	for (std::uint32_t Binding : Registration.Bindings)
	{
		if (Binding == 0) { return {EUtilityClientStatus::InvalidInput}; }
	}
	std::uint32_t Slot = UtilityClientNoSlot;
	for (std::uint32_t Index = 0; Index < State->Agents.size(); ++Index)
	{
		if (!State->Agents[Index].bUsed) { Slot = Index; break; }
	}
	if (Slot == UtilityClientNoSlot) { return {EUtilityClientStatus::Full}; }
	if (NextGeneration > MaxGeneration || NextOperation == std::numeric_limits<std::uint64_t>::max())
	{
		return {EUtilityClientStatus::IdentityExhausted};
	}
	AIRuntime::FUtilityCatalogTransaction Transaction;
	const FUtilityClientResult Cached = State->CacheProfile(Registration.Profile, Transaction);
	if (Cached.Status != EUtilityClientStatus::Ready) { return Cached; }
	FUtilityRuntimeProfileLease Canonical = Transaction.CanonicalProfile();
	AIRuntime::FUtilityRevisionKey Key;
	const auto Published = State->Publisher.TryPublish(Canonical, Key);
	if (Published != AIRuntime::EUtilityPublicationStatus::Ready) { return UtilityClientPublication(Published); }
	const auto Committed = Transaction.Commit();
	if (Committed != AIRuntime::EUtilityPublicationStatus::Ready) { return UtilityClientPublication(Committed); }
	auto& Agent = State->Agents[Slot];
	Agent = {};
	Agent.bUsed = true;
	Agent.Generation = NextGeneration++;
	Agent.RegisterOperation = NextOperation++;
	Agent.Profile = std::move(Canonical);
	Agent.Revision = Key;
	Agent.bFar = Registration.bFar;
	Agent.BindingCount = static_cast<std::uint32_t>(Registration.Bindings.size());
	std::copy(Registration.Bindings.begin(), Registration.Bindings.end(), Agent.Bindings.begin());
	Mailboxes[Slot].store(Agent.Generation << 1, std::memory_order_release);
	Out = {Identity, Agent.Generation, Slot};
	return {EUtilityClientStatus::Queued, AIRuntime::ERuntimeStatus::Ready, AIRuntime::EUtilityPublicationStatus::Ready, Agent.RegisterOperation};
}

FUtilityClientResult FUtilityClientSession::RequestRetire(FUtilityClientToken Token) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (Token.Session != Identity || Token.Slot >= Mailboxes.size() || Token.Generation == 0 || Token.Generation > MaxGeneration)
	{
		return {EUtilityClientStatus::StaleToken};
	}
	std::uint64_t Expected = Token.Generation << 1;
	if (Mailboxes[Token.Slot].compare_exchange_strong(Expected, Expected | 1, std::memory_order_acq_rel)
		|| Expected == ((Token.Generation << 1) | 1))
	{
		return {EUtilityClientStatus::Queued};
	}
	return {EUtilityClientStatus::StaleToken};
}

void FUtilityClientState::DropAgent(std::uint32_t Slot) noexcept
{
	for (auto& Item : Outbox)
	{
		if (Item.bUsed && Item.Token.Slot == Slot && Item.Token.Generation == Agents[Slot].Generation)
		{
			Item = {};
		}
	}
	if (auto* Item = Capture(Slot)) { *Item = {}; }
	Mailboxes[Slot].store(0, std::memory_order_release);
	Agents[Slot] = {};
}

FUtilityClientResult FUtilityClientSession::ReadMirror(FUtilityClientToken Token, FUtilityClientMirror& Out) const noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (!State->Valid(Token)) { return {EUtilityClientStatus::StaleToken}; }
	FUtilityClientMirror Candidate = State->Agents[Token.Slot].Mirror;
	Candidate.bRetiring = State->Retiring(Token.Slot);
	Out = Candidate;
	return {};
}

FUtilityClientResult FUtilityClientSession::Close() noexcept
{
	CloseRequested.store(true, std::memory_order_release);
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	// Prepare requires quiescence. These immutable role anchors remain stable during ordinary operations.
	State->Ports.Requests.RequestClose();
	State->Profiles->Close();
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {}; }
	State->bClosed = true;
	for (std::uint32_t Slot = 0; Slot < State->Agents.size(); ++Slot)
	{
		State->DropAgent(Slot);
	}
	for (auto& Item : State->Pending) { Item = {}; }
	return {};
}
}
