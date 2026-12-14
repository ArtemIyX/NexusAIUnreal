#include "AIRuntime/SpatialClientSession.h"
#include "SpatialClientState.h"

namespace Nexus::AIRuntime
{
namespace
{
std::atomic_uint64_t SpatialClientNextIdentity{1};
std::uint64_t SpatialClientAcquireIdentity() noexcept
{
	auto Next = SpatialClientNextIdentity.load(std::memory_order_relaxed);
	while (Next != std::numeric_limits<std::uint64_t>::max())
	{
		if (SpatialClientNextIdentity.compare_exchange_weak(Next, Next + 1, std::memory_order_relaxed))
		{
			return Next;
		}
	}
	return 0;
}
bool SpatialClientAdd(std::uint64_t Count, std::uint64_t Size, std::uint64_t& Total) noexcept
{
	const auto Max = static_cast<std::uint64_t>(std::numeric_limits<std::ptrdiff_t>::max());
	if (Total > Max || (Count && Size > (Max - Total) / Count))
	{
		return false;
	}
	Total += Count * Size;
	return true;
}
bool SpatialClientSnapshotConfig(const FSpatialClientConfig& Config, const AITransport::FRequestLimits& Limits,
								 AITransport::FSnapshotConfig& Out) noexcept
{
	const auto Leases =
		(static_cast<std::uint64_t>(Config.MaxPending) + 1) * (static_cast<std::uint64_t>(Limits.InputSnapshotClones) + 1) + 1;
	if (Leases > std::numeric_limits<std::uint32_t>::max())
	{
		return false;
	}
	Out = {Config.MaxPending + 1, SpatialClientSnapshotBytes, static_cast<std::uint32_t>(Leases),
		   static_cast<std::size_t>(Config.MaxReservedBytes)};
	return true;
}
bool SpatialClientSameLimits(const AITransport::FRequestLimits& A, const AITransport::FRequestLimits& B) noexcept
{
	return A.MaxOutstanding == B.MaxOutstanding && A.RequestQueueSlots == B.RequestQueueSlots && A.CancelQueueSlots == B.CancelQueueSlots &&
		   A.TraceRecords == B.TraceRecords && A.MaxRequestBytes == B.MaxRequestBytes && A.MaxReplyBytes == B.MaxReplyBytes &&
		   A.MaxSnapshotBytes == B.MaxSnapshotBytes && A.MaxReservedBytes == B.MaxReservedBytes &&
		   A.InputSnapshotClones == B.InputSnapshotClones;
}
} // namespace
FSpatialClientSession::FSpatialClientSession() noexcept : Identity(SpatialClientAcquireIdentity()) {}
FSpatialClientSession::~FSpatialClientSession() noexcept
{
	if (State)
	{
		State->Close();
	}
}
FSpatialClientResult FSpatialClientSession::Measure(const FSpatialClientConfig& Config, const AITransport::FRequestLimits& Limits,
													FSpatialClientCapacity& Out) noexcept
{
	constexpr std::uint32_t MaxArtifacts = 64;
	if (Config.MaxTiles > MaxSpatialClientEntries || Config.MaxQueries > MaxSpatialClientEntries ||
		(!Config.MaxTiles && !Config.MaxQueries) || !Config.MaxOutbox || Config.MaxOutbox > MaxSpatialClientEntries || !Config.MaxPending ||
		Config.MaxPending > MaxSpatialClientEntries || Config.ArtifactSlots > MaxArtifacts ||
		Config.MaxTransfers > MaxSpatialClientEntries ||
		(Config.ArtifactSlots && Config.MaxTransfers &&
		 (Config.MaxTransfers > Config.ArtifactSlots || Config.MaxTransfers > Config.MaxPending)) ||
		Limits.MaxOutstanding < Config.MaxPending || Limits.MaxRequestBytes < AITransport::MaxInlinePayloadBytes ||
		Limits.MaxReplyBytes < SpatialQueryReplyHeaderBytes + SpatialQueryMaxChunkBytes ||
		Limits.MaxSnapshotBytes < SpatialClientSnapshotBytes)
	{
		return {ESpatialClientStatus::InvalidConfiguration};
	}
	AITransport::FChannelCapacity Flow, Snapshot;
	AITransport::FSnapshotConfig SnapshotConfig;
	if (!SpatialClientSnapshotConfig(Config, Limits, SnapshotConfig) ||
		AITransport::FRequestChannel::Measure(Limits, Flow) != AITransport::ETransportStatus::Success ||
		AITransport::FSnapshotStore::Measure(SnapshotConfig, Snapshot) != AITransport::ETransportStatus::Success)
	{
		return {ESpatialClientStatus::InvalidConfiguration};
	}
	const auto Artifacts = Config.MaxTransfers ? Config.ArtifactSlots : 0;
	const auto Transfers = Artifacts ? Config.MaxTransfers : 0;
	std::uint64_t Bytes = sizeof(FSpatialClientSession) + sizeof(FSpatialClientState);
	if (!SpatialClientAdd(Config.MaxTiles, sizeof(FSpatialClientTile), Bytes) ||
		!SpatialClientAdd(Config.MaxQueries, sizeof(FSpatialClientQuery), Bytes) ||
		!SpatialClientAdd(Config.MaxOutbox, sizeof(FSpatialClientCommand), Bytes) ||
		!SpatialClientAdd(Config.MaxPending, sizeof(FSpatialClientPending), Bytes) ||
		!SpatialClientAdd(Artifacts, sizeof(FSpatialClientArtifactSlot) + RuntimeSupport::SharedAllocationSize<FSpatialClientArtifact>(),
						  Bytes) ||
		!SpatialClientAdd(Transfers, sizeof(FSpatialClientTransfer), Bytes) || !SpatialClientAdd(1, Snapshot.ReservedBytes, Bytes))
	{
		return {ESpatialClientStatus::Full};
	}
	FSpatialClientCapacity Capacity{Bytes, Flow.ReservedBytes, Bytes, 1 + Snapshot.AllocationCount + Artifacts};
	for (const auto Count : {Config.MaxTiles, Config.MaxQueries, Config.MaxOutbox, Config.MaxPending, Artifacts, Transfers})
	{
		Capacity.AllocationCount += Count ? 1 : 0;
	}
	if (!SpatialClientAdd(1, Flow.ReservedBytes, Capacity.ReservedBytes) || Capacity.ReservedBytes > Config.MaxReservedBytes)
	{
		return {ESpatialClientStatus::Full};
	}
	Out = Capacity;
	return {};
}
bool FSpatialClientState::Allocate(const FSpatialClientConfig& Config, const AITransport::FRequestLimits& Limits,
								   RuntimeSupport::TUnique<FSpatialClientState>& Out) noexcept
{
	auto Candidate = RuntimeSupport::TryMakeUnique<FSpatialClientState>();
	const auto Artifacts = Config.MaxTransfers ? Config.ArtifactSlots : 0;
	const auto Transfers = Artifacts ? Config.MaxTransfers : 0;
	if (!Candidate || !Candidate->Tiles.TryResize(Config.MaxTiles) || !Candidate->Queries.TryResize(Config.MaxQueries) ||
		!Candidate->Outbox.TryResize(Config.MaxOutbox) || !Candidate->Pending.TryResize(Config.MaxPending) ||
		!Candidate->Artifacts.TryResize(Artifacts) || !Candidate->Transfers.TryResize(Transfers))
	{
		return false;
	}
	for (auto& Slot : SpatialClientItems(Candidate->Artifacts))
	{
		Slot.Value = RuntimeSupport::TryMakeShared<FSpatialClientArtifact>(FSpatialClientArtifact::FConstructionToken{});
		if (!Slot.Value)
		{
			return false;
		}
	}
	AITransport::FSnapshotConfig SnapshotConfig;
	if (!SpatialClientSnapshotConfig(Config, Limits, SnapshotConfig) ||
		Candidate->Snapshots.Prepare(SnapshotConfig) != AITransport::ETransportStatus::Success)
	{
		return false;
	}
	Candidate->Config = Config;
	Out = std::move(Candidate);
	return true;
}
FSpatialClientResult FSpatialClientSession::Prepare(const FSpatialClientConfig& Config, FSpatialClientPorts&& Ports) noexcept
{
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	if (!Lock)
	{
		return {ESpatialClientStatus::Busy};
	}
	if (State && ((!State->bClosed && !CloseRequested.load(std::memory_order_acquire)) || !State->CanReplaceStorage()))
	{
		return {ESpatialClientStatus::Busy};
	}
	if (!Identity)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	const auto Binding = Ports.Requests.GetBinding();
	if (Ports.Requests.IsClosed())
	{
		return {ESpatialClientStatus::Closed};
	}
	if (!Binding.Flow || !Binding.Pair.Registry || !Binding.Pair.Generation || !Binding.Requester.Id || !Binding.Responder.Id ||
		!Binding.Requester.Generation || !Binding.Responder.Generation || Binding.Requester.Registry != Binding.Pair.Registry ||
		Binding.Responder.Registry != Binding.Pair.Registry || Binding != Ports.Replies.GetBinding() ||
		Ports.Requests.HasIssuedRequests() || !SpatialClientSameLimits(Ports.Requests.GetLimits(), Ports.Replies.GetLimits()))
	{
		return {ESpatialClientStatus::InvalidInput};
	}
	FSpatialClientCapacity Capacity;
	const auto Measured = Measure(Config, Ports.Requests.GetLimits(), Capacity);
	if (Measured.Status != ESpatialClientStatus::Ready)
	{
		return Measured;
	}
	RuntimeSupport::TUnique<FSpatialClientState> Candidate;
	if (!FSpatialClientState::Allocate(Config, Ports.Requests.GetLimits(), Candidate))
	{
		return {ESpatialClientStatus::AllocationFailure};
	}
	if (Ports.Requests.IsClosed())
	{
		return {ESpatialClientStatus::Closed};
	}
	Candidate->Identity = Identity;
	Candidate->TileMailboxes = TileMailboxes.data();
	Candidate->QueryMailboxes = QueryMailboxes.data();
	Candidate->Ports = std::move(Ports);
	if (State)
	{
		State->Close();
	}
	State = std::move(Candidate);
	for (auto& Mailbox : TileMailboxes)
	{
		Mailbox.store(0, std::memory_order_release);
	}
	for (auto& Mailbox : QueryMailboxes)
	{
		Mailbox.store(0, std::memory_order_release);
	}
	CloseRequested.store(false, std::memory_order_release);
	return {};
}
bool FSpatialClientState::CanReplaceStorage() const noexcept
{
	if (Snapshots.HasExternalReferences())
	{
		return false;
	}
	for (const auto& Slot : SpatialClientItems(Artifacts))
	{
		if (!Slot.Value.IsUnique())
		{
			return false;
		}
	}
	return true;
}
void FSpatialClientState::Close() noexcept
{
	if (bClosed)
	{
		return;
	}
	bClosed = true;
	Ports.Requests.RequestClose();
	Snapshots.Close();
	RetrySnapshot.Reset();
	for (auto& Tile : SpatialClientItems(Tiles))
	{
		Tile.Publications = {};
		Tile.bUsed = false;
	}
	for (auto& Query : SpatialClientItems(Queries))
	{
		Query.Artifact.reset();
		Query.bUsed = false;
	}
	for (auto& Command : SpatialClientItems(Outbox))
	{
		Command.bUsed = false;
	}
	for (auto& Item : SpatialClientItems(Pending))
	{
		Item.bUsed = false;
	}
	for (auto& Transfer : SpatialClientItems(Transfers))
	{
		Transfer = {};
	}
	for (auto& Slot : SpatialClientItems(Artifacts))
	{
		Slot.bReserved = false;
	}
	for (std::uint32_t Index = 0; Index < Config.MaxTiles; ++Index)
	{
		TileMailboxes[Index].store(0, std::memory_order_release);
	}
	for (std::uint32_t Index = 0; Index < Config.MaxQueries; ++Index)
	{
		QueryMailboxes[Index].store(0, std::memory_order_release);
	}
	ReplyScratch.Snapshot.Reset();
}
bool FSpatialClientState::Valid(FSpatialClientTarget Target) const noexcept
{
	return Target.bQuery
			   ? Target.Slot < Queries.size() && Queries[Target.Slot].bUsed && Queries[Target.Slot].Generation == Target.Generation
			   : Target.Slot < Tiles.size() && Tiles[Target.Slot].bUsed && Tiles[Target.Slot].Generation == Target.Generation;
}
bool FSpatialClientState::Retiring(FSpatialClientTarget Target) const noexcept
{
	return ((Target.bQuery ? QueryMailboxes : TileMailboxes)[Target.Slot].load(std::memory_order_acquire) & 1) != 0;
}
std::uint32_t FSpatialClientState::PendingCount() const noexcept
{
	std::uint32_t Count = 0;
	for (const auto& Item : SpatialClientItems(Pending))
	{
		Count += Item.bUsed;
	}
	return Count;
}
bool FSpatialClientState::HasPending(FSpatialClientTarget Target, std::uint8_t Kind, bool bQuery) const noexcept
{
	for (const auto& Item : SpatialClientItems(Pending))
	{
		if (Item.bUsed && Item.Target == Target && Item.Kind == Kind && Item.bQuery == bQuery)
		{
			return true;
		}
	}
	for (const auto& Item : SpatialClientItems(Outbox))
	{
		if (Item.bUsed && Item.Target == Target && Item.Kind == Kind && Item.bQuery == bQuery)
		{
			return true;
		}
	}
	return false;
}
bool FSpatialClientSession::HasRetainedArtifacts() const noexcept
{
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	return !Lock || (State && !State->CanReplaceStorage());
}
FSpatialClientResult FSpatialClientSession::Close() noexcept
{
	CloseRequested.store(true, std::memory_order_release);
	// Cold controls keep this role stable; its atomic publication fence must not wait behind an active Pump.
	if (State)
	{
		State->Ports.Requests.RequestClose();
	}
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	return {Lock ? ESpatialClientStatus::Ready : ESpatialClientStatus::Queued};
}
FSpatialClientResult FSpatialClientSession::RequestRetireTile(FSpatialClientTileToken Tile) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire))
	{
		return {ESpatialClientStatus::Closed};
	}
	if (Tile.Session != Identity || !Tile.Generation || Tile.Generation > SpatialClientMaxGeneration || Tile.Slot >= TileMailboxes.size())
	{
		return {ESpatialClientStatus::StaleToken};
	}
	auto Expected = Tile.Generation << 1;
	if (!TileMailboxes[Tile.Slot].compare_exchange_strong(Expected, Expected | 1, std::memory_order_acq_rel) &&
		Expected != ((Tile.Generation << 1) | 1))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	return {ESpatialClientStatus::Queued};
}
FSpatialClientResult FSpatialClientSession::RequestReleaseQuery(FSpatialClientQueryToken Query) noexcept
{
	if (CloseRequested.load(std::memory_order_acquire))
	{
		return {ESpatialClientStatus::Closed};
	}
	if (Query.Session != Identity || !Query.Generation || Query.Generation > SpatialClientMaxGeneration ||
		Query.Slot >= QueryMailboxes.size())
	{
		return {ESpatialClientStatus::StaleToken};
	}
	auto Expected = Query.Generation << 1;
	if (!QueryMailboxes[Query.Slot].compare_exchange_strong(Expected, Expected | 1, std::memory_order_acq_rel) &&
		Expected != ((Query.Generation << 1) | 1))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	return {ESpatialClientStatus::Queued};
}
FSpatialClientResult FSpatialClientSession::ReadTileMirror(FSpatialClientTileToken Tile, FSpatialClientTileMirror& Out) const noexcept
{
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	if (!Lock)
	{
		return {ESpatialClientStatus::Busy};
	}
	if (!State)
	{
		return {ESpatialClientStatus::NotPrepared};
	}
	if (State->bClosed || CloseRequested.load(std::memory_order_acquire))
	{
		return {ESpatialClientStatus::Closed};
	}
	const FSpatialClientTarget Target{Tile.Generation, Tile.Slot, false};
	if (Tile.Session != Identity || !State->Valid(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	Out = State->Tiles[Tile.Slot].Mirror;
	Out.bRetiring = State->Retiring(Target);
	return {};
}
FSpatialClientResult FSpatialClientSession::ReadQueryMirror(FSpatialClientQueryToken Query, FSpatialClientQueryMirror& Out) const noexcept
{
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	if (!Lock)
	{
		return {ESpatialClientStatus::Busy};
	}
	if (!State)
	{
		return {ESpatialClientStatus::NotPrepared};
	}
	if (State->bClosed || CloseRequested.load(std::memory_order_acquire))
	{
		return {ESpatialClientStatus::Closed};
	}
	const FSpatialClientTarget Target{Query.Generation, Query.Slot, true};
	if (Query.Session != Identity || !State->Valid(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	Out = State->Queries[Query.Slot].Mirror;
	Out.bReleasing = State->Retiring(Target);
	return {};
}
void FSpatialClientState::Progress(FSpatialClientProgress& Out) const noexcept
{
	Out.bClosed = bClosed;
	Out.Pending = PendingCount();
	for (const auto& Tile : SpatialClientItems(Tiles))
	{
		Out.LiveTiles += Tile.bUsed;
	}
	for (const auto& Query : SpatialClientItems(Queries))
	{
		Out.LiveQueries += Query.bUsed;
	}
	for (const auto& Command : SpatialClientItems(Outbox))
	{
		Out.Queued += Command.bUsed;
	}
	for (const auto& Transfer : SpatialClientItems(Transfers))
	{
		Out.Transfers += Transfer.bUsed;
	}
}
FSpatialClientResult FSpatialClientSession::Pump(FSpatialClientPumpLimits Limits, FSpatialClientProgress& Out) noexcept
{
	FSpatialClientGate Lock(Gate, State, CloseRequested);
	if (!Lock)
	{
		return {ESpatialClientStatus::Busy};
	}
	if (!State)
	{
		return {ESpatialClientStatus::NotPrepared};
	}
	if (CloseRequested.load(std::memory_order_acquire))
	{
		State->Close();
	}
	if (State->bClosed)
	{
		return {ESpatialClientStatus::Closed};
	}
	FSpatialClientProgress Progress;
	for (std::uint32_t Index = 0; Index < Limits.Receive; ++Index)
	{
		const auto Count = Progress.Received;
		State->Receive(Progress);
		if (Count == Progress.Received)
		{
			break;
		}
	}
	if (State->Sequence == UINT64_MAX || State->SnapshotRevision == UINT64_MAX)
	{
		// No further unique sends/publications are possible. Receive within budget, then detach without an ACK.
		State->Close();
		return {ESpatialClientStatus::IdentityExhausted};
	}
	State->Lifecycle();
	for (std::uint32_t Index = 0; Index < Limits.Submit; ++Index)
	{
		bool bSent = false;
		for (std::uint8_t Attempt = 0; Attempt < static_cast<std::uint8_t>(ESpatialClientLane::Count); ++Attempt)
		{
			const auto Lane = static_cast<ESpatialClientLane>((static_cast<std::uint8_t>(State->NextLane) + Attempt) %
															  static_cast<std::uint8_t>(ESpatialClientLane::Count));
			bSent = Lane == ESpatialClientLane::Observation ? State->Observe()
					: Lane == ESpatialClientLane::Readback	? State->Readback()
															: State->Send(Lane);
			if (bSent)
			{
				State->NextLane = static_cast<ESpatialClientLane>((static_cast<std::uint8_t>(Lane) + 1) %
																  static_cast<std::uint8_t>(ESpatialClientLane::Count));
				break;
			}
		}
		if (!bSent)
		{
			break;
		}
		++Progress.Submitted;
	}
	State->Progress(Progress);
	Out = Progress;
	return {};
}
} // namespace Nexus::AIRuntime
