#include "UtilityClientState.h"

namespace Nexus::Utility
{
FUtilityClientResult FUtilityClientSession::TryArmCapture(FUtilityClientToken Token, std::uint64_t& OutLocalGeneration) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (State->bClosed) { return {EUtilityClientStatus::Closed}; }
	if (!State->Valid(Token) || State->Retiring(Token.Slot)) { return {EUtilityClientStatus::StaleToken}; }
	FUtilityClientCapture* Item = State->Capture(Token.Slot);
	if (Item && (Item->View.bArming || Item->bReleaseQueued)) { return {EUtilityClientStatus::Busy}; }
	if (!Item)
	{
		for (auto& Candidate : State->Captures)
		{
			if (!Candidate.bUsed) { Item = &Candidate; break; }
		}
	}
	if (!Item) { return {EUtilityClientStatus::Full}; }
	if (State->NextCaptureGeneration == std::numeric_limits<std::uint64_t>::max()) { return {EUtilityClientStatus::IdentityExhausted}; }
	const std::uint64_t Generation = State->NextCaptureGeneration;
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::ArmCapture;
	const auto Result = State->Enqueue(Token, Command, {}, NextOperation, Generation);
	if (Result.Status != EUtilityClientStatus::Queued) { return Result; }
	++NextOperation;
	++State->NextCaptureGeneration;
	Item->bUsed = true;
	Item->AgentSlot = Token.Slot;
	Item->AgentGeneration = Token.Generation;
	Item->View.bArming = true;
	Item->PendingGeneration = Generation;
	OutLocalGeneration = Generation;
	return Result;
}

FUtilityClientResult FUtilityClientSession::ReadCaptureState(FUtilityClientToken Token, FUtilityClientCaptureState& Out) const noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (!State->Valid(Token) || State->Retiring(Token.Slot)) { return {EUtilityClientStatus::StaleToken}; }
	const auto* Item = State->Capture(Token.Slot);
	if (!Item) { return {EUtilityClientStatus::Pending}; }
	Out = Item->View;
	return {};
}

FUtilityClientResult FUtilityClientSession::CopyCapture(FUtilityClientToken Token, AIRuntime::FUtilityCaptureArtifact& Out) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (!State->Valid(Token) || State->Retiring(Token.Slot)) { return {EUtilityClientStatus::StaleToken}; }
	auto* Item = State->Capture(Token.Slot);
	if (!Item || !Item->View.bComplete) { return {EUtilityClientStatus::Pending}; }
	if (!Item->View.bDecoded)
	{
		AIRuntime::FUtilityCaptureArtifact Candidate;
		const auto Error = AIRuntime::FUtilityCaptureCodec::LoadScalar(std::span{Item->Bytes}.first(Item->View.TotalBytes), Candidate);
		if (Error)
		{
			Item->View.LastResult = {Error.Status == EUtilityProfileStatus::AllocationFailure
				? EUtilityClientStatus::AllocationFailure : EUtilityClientStatus::ProtocolFailure};
			return Item->View.LastResult;
		}
		if (Candidate.Token.Agent != State->Agents[Token.Slot].Mirror.Agent
			|| Candidate.Token.Generation != Item->View.ServerGeneration || Candidate.PostDecision.Key != Candidate.Token.Agent)
		{
			return {EUtilityClientStatus::ProtocolFailure};
		}
		AIRuntime::FUtilityCatalogTransaction Transaction;
		const auto Cached = State->CacheProfile(Candidate.DecisionInputs.Profile, Transaction);
		if (Cached.Status != EUtilityClientStatus::Ready) { return Cached; }
		Candidate.DecisionInputs.Profile = Transaction.CanonicalProfile();
		const auto Committed = Transaction.Commit();
		if (Committed != AIRuntime::EUtilityPublicationStatus::Ready) { return UtilityClientPublication(Committed); }
		Item->Artifact = std::move(Candidate);
		Item->View.bDecoded = true;
		Item->View.LastResult = {};
	}
	Out = Item->Artifact;
	return {};
}

FUtilityClientResult FUtilityClientSession::TryReleaseCapture(FUtilityClientToken Token) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	FUtilityClientGate Lock(Gate);
	if (!Lock) { return {EUtilityClientStatus::Busy}; }
	if (CloseRequested.load(std::memory_order_acquire)) { return {EUtilityClientStatus::Closed}; }
	if (!State) { return {EUtilityClientStatus::NotPrepared}; }
	if (!State->Valid(Token) || State->Retiring(Token.Slot)) { return {EUtilityClientStatus::StaleToken}; }
	auto* Item = State->Capture(Token.Slot);
	if (!Item || Item->View.ServerGeneration == 0 || Item->View.bArming || Item->bReleaseQueued) { return {EUtilityClientStatus::Pending}; }
	AIRuntime::FUtilityCommandView Command;
	Command.Kind = AIRuntime::EUtilityCommand::ReleaseCapture;
	Command.CaptureGeneration = Item->View.ServerGeneration;
	const auto Result = State->Enqueue(Token, Command, {}, NextOperation, Item->View.LocalGeneration);
	if (Result.Status == EUtilityClientStatus::Queued) { ++NextOperation; Item->bReleaseQueued = true; }
	return Result;
}

bool FUtilityClientState::SubmitCapture(FUtilityClientProgress& Progress) noexcept
{
	for (std::uint32_t Attempt = 0; Attempt < Captures.size(); ++Attempt)
	{
		auto& Item = Captures[CaptureCursor++ % static_cast<std::uint32_t>(Captures.size())];
		if (!Item.bUsed || Item.View.ServerGeneration == 0 || Item.View.bComplete || Item.View.bArming
			|| Item.bChunkSent || Item.bReleaseQueued || Item.NextReadPump > PumpOrdinal || Retiring(Item.AgentSlot)
			|| !Agents[Item.AgentSlot].Mirror.bRegistered)
		{
			continue;
		}
		AIRuntime::FUtilityCommandView Command;
		Command.Kind = AIRuntime::EUtilityCommand::ReadCaptureChunk;
		Command.CaptureGeneration = Item.View.ServerGeneration;
		Command.CaptureOffset = Item.View.AssembledBytes;
		Command.CaptureLength = static_cast<std::uint16_t>(AIRuntime::MaxUtilityCaptureChunkBytes);
		if (Submit(Item.AgentSlot, Command, 0, true, Item.View.LocalGeneration, Progress))
		{
			Item.bChunkSent = true;
			return true;
		}
		return false;
	}
	return false;
}

void FUtilityClientState::ApplyCapture(const FUtilityClientPending& Record, const AIRuntime::FUtilityCommandReply& Reply) noexcept
{
	auto* Item = Capture(Record.Token.Slot);
	if (!Item) { return; }
	if (Record.Kind == AIRuntime::EUtilityCommand::ArmCapture)
	{
		if (!Item->View.bArming || Item->PendingGeneration != Record.CaptureLocalGeneration) { return; }
		Item->View.bArming = false;
		if (Reply.Status != AIRuntime::ERuntimeStatus::Ready || Reply.Capture.Generation == 0)
		{
			Item->View.LastResult = {EUtilityClientStatus::ProtocolFailure, Reply.Status};
			if (Item->View.ServerGeneration == 0) { *Item = {}; }
			return;
		}
		Item->View.LocalGeneration = Record.CaptureLocalGeneration;
		Item->View.ServerGeneration = Reply.Capture.Generation;
		Item->View.AssembledBytes = 0;
		Item->View.TotalBytes = 0;
		Item->View.bComplete = false;
		Item->View.bDecoded = false;
		Item->View.LastResult = {EUtilityClientStatus::Pending};
		Item->bChunkSent = false;
		Item->NextReadPump = PumpOrdinal + 1;
		return;
	}
	if (Record.CaptureLocalGeneration != Item->View.LocalGeneration || Record.CaptureServerGeneration != Item->View.ServerGeneration)
	{
		return;
	}
	if (Record.Kind == AIRuntime::EUtilityCommand::ReleaseCapture)
	{
		if (Reply.Status == AIRuntime::ERuntimeStatus::Ready || Reply.Status == AIRuntime::ERuntimeStatus::StaleCapture) { *Item = {}; }
		else { Item->bReleaseQueued = false; Item->View.LastResult = {EUtilityClientStatus::ProtocolFailure, Reply.Status}; }
		return;
	}
	if (Reply.Status != AIRuntime::ERuntimeStatus::Ready || Reply.Capture.Generation != Item->View.ServerGeneration)
	{
		Item->View.LastResult = {EUtilityClientStatus::ProtocolFailure, Reply.Status};
		Item->NextReadPump = std::numeric_limits<std::uint64_t>::max();
		return;
	}
	Item->NextReadPump = PumpOrdinal + 1;
	if (Reply.Capture.State == AIRuntime::EUtilityCaptureState::Pending)
	{
		Item->View.LastResult = {EUtilityClientStatus::Pending};
		return;
	}
	const auto& CaptureReply = Reply.Capture;
	if (CaptureReply.TotalBytes == 0 || CaptureReply.TotalBytes > Item->Bytes.size()
		|| CaptureReply.Offset != Record.CaptureOffset || CaptureReply.Offset != Item->View.AssembledBytes
		|| CaptureReply.Chunk.empty() || CaptureReply.Chunk.size() > AIRuntime::MaxUtilityCaptureChunkBytes
		|| CaptureReply.Chunk.size() > CaptureReply.TotalBytes - (std::min)(CaptureReply.Offset, CaptureReply.TotalBytes)
		|| (Item->View.TotalBytes != 0 && Item->View.TotalBytes != CaptureReply.TotalBytes))
	{
		Item->View.LastResult = {EUtilityClientStatus::ProtocolFailure};
		Item->NextReadPump = std::numeric_limits<std::uint64_t>::max();
		return;
	}
	std::copy(CaptureReply.Chunk.begin(), CaptureReply.Chunk.end(), Item->Bytes.begin() + CaptureReply.Offset);
	Item->View.TotalBytes = CaptureReply.TotalBytes;
	Item->View.AssembledBytes += static_cast<std::uint32_t>(CaptureReply.Chunk.size());
	Item->View.bComplete = Item->View.AssembledBytes == Item->View.TotalBytes;
	Item->View.LastResult = {Item->View.bComplete ? EUtilityClientStatus::Ready : EUtilityClientStatus::Pending};
}
}
