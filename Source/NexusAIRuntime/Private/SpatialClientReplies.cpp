#include "AIRuntime/SpatialClientSession.h"
#include "SpatialClientState.h"

namespace Nexus::AIRuntime
{
void FSpatialClientState::Lifecycle() noexcept
{
	for (std::uint32_t Index = 0; Index < Tiles.size(); ++Index)
	{
		auto& Tile = Tiles[Index];
		const FSpatialClientTarget Target{Tile.Generation, Index, false};
		if (!Tile.bUsed || !Retiring(Target))
		{
			continue;
		}
		Tile.Mirror.bRetiring = true;
		for (auto& Transfer : SpatialClientItems(Transfers))
		{
			if (Transfer.bUsed && Transfer.Target == Target)
			{
				Transfer.bCancelled = true;
			}
		}
		for (std::uint32_t Slot = 0; Slot < Outbox.size(); ++Slot)
		{
			auto& Command = Outbox[Slot];
			if (!Command.bUsed || Command.Target != Target || Command.Kind == static_cast<std::uint8_t>(ESpatialCommand::Retire))
			{
				continue;
			}
			Command.bUsed = false;
			if (RetryCommand == Slot)
			{
				RetrySnapshot.Reset();
				RetryCommand = SpatialClientNoSlot;
			}
		}
		if (!Tile.bRegisterSent ||
			(!Tile.Mirror.bRegistered && !HasPending(Target, static_cast<std::uint8_t>(ESpatialCommand::Register), false)))
		{
			Tile = {};
			TileMailboxes[Index].store(0, std::memory_order_release);
			continue;
		}
	}
	for (std::uint32_t Index = 0; Index < Queries.size(); ++Index)
	{
		auto& Query = Queries[Index];
		const FSpatialClientTarget Target{Query.Generation, Index, true};
		if (!Query.bUsed)
		{
			continue;
		}
		for (const auto& Command : SpatialClientItems(Outbox))
		{
			if (Command.bUsed && Command.Target == Target && Command.bNeedsTile &&
				(!Valid({Command.Dependency.Generation, Command.Dependency.Slot, false}) ||
				 Retiring({Command.Dependency.Generation, Command.Dependency.Slot, false})))
			{
				QueryMailboxes[Index].fetch_or(1, std::memory_order_acq_rel);
			}
		}
		if (!Retiring(Target))
		{
			continue;
		}
		Query.Mirror.bReleasing = true;
		for (auto& Transfer : SpatialClientItems(Transfers))
		{
			if (Transfer.bUsed && Transfer.Target == Target)
			{
				Transfer.bCancelled = true;
			}
		}
		for (std::uint32_t Slot = 0; Slot < Outbox.size(); ++Slot)
		{
			auto& Command = Outbox[Slot];
			if (!Command.bUsed || Command.Target != Target || Command.Kind == static_cast<std::uint8_t>(ESpatialQueryCommand::Release))
			{
				continue;
			}
			Command.bUsed = false;
			if (RetryCommand == Slot)
			{
				RetrySnapshot.Reset();
				RetryCommand = SpatialClientNoSlot;
			}
		}
		if (!Query.bSubmitSent ||
			(!Query.Mirror.bSubmitted && !HasPending(Target, static_cast<std::uint8_t>(ESpatialQueryCommand::Submit), true)))
		{
			Query = {};
			QueryMailboxes[Index].store(0, std::memory_order_release);
			continue;
		}
	}
}
bool FSpatialClientState::Observe() noexcept
{
	const auto ObservationLimit = Config.MaxPending > 1 ? Config.MaxPending - 1 : 1;
	auto TryTiles = [&]() noexcept
	{
		if (PendingCount() >= ObservationLimit)
		{
			return false;
		}
		for (std::uint32_t Count = 0; Count < Tiles.size(); ++Count)
		{
			const auto Index = (TileCursor + Count) % static_cast<std::uint32_t>(Tiles.size());
			auto& Tile = Tiles[Index];
			const FSpatialClientTarget Target{Tile.Generation, Index, false};
			if (!Tile.bUsed || Retiring(Target) || !Tile.Mirror.bRegistered ||
				HasPending(Target, static_cast<std::uint8_t>(ESpatialCommand::ReadTile), false))
			{
				continue;
			}
			FSpatialCommandView Command;
			Command.Kind = ESpatialCommand::ReadTile;
			Command.Tile = Tile.Mirror.Observation.Key;
			Command.Incarnation = Tile.Mirror.Observation.Incarnation;
			FSpatialCommandSizes Sizes;
			if (EncodeSpatialCommand(Command, PayloadScratch, {}, Sizes) != ERuntimeStatus::Ready)
			{
				continue;
			}
			if (SendBytes(std::span{PayloadScratch}.first(Sizes.PayloadBytes), false, static_cast<std::uint8_t>(Command.Kind), Target, 0))
			{
				TileCursor = (Index + 1) % static_cast<std::uint32_t>(Tiles.size());
				bTileObservationFirst = false;
				return true;
			}
		}
		return false;
	};
	if (bTileObservationFirst && TryTiles())
	{
		return true;
	}
	for (std::uint32_t Count = 0; Count < Queries.size(); ++Count)
	{
		const auto Index = (QueryCursor + Count) % static_cast<std::uint32_t>(Queries.size());
		auto& Query = Queries[Index];
		const FSpatialClientTarget Target{Query.Generation, Index, true};
		if (!Query.bUsed || Retiring(Target) || !Query.Mirror.bSubmitted)
		{
			continue;
		}
		if (Query.Mirror.Observation.Status == Spatial::ESpatialStatus::Ready ||
			Query.Mirror.Observation.Status == Spatial::ESpatialStatus::Empty)
		{
			if (!Query.Artifact && !Query.bReadbackFailed)
			{
				static_cast<void>(StartTransfer(Target, ESpatialClientArtifact::Query));
			}
			continue;
		}
		if (Query.Mirror.Observation.Status != Spatial::ESpatialStatus::Pending || PendingCount() >= ObservationLimit ||
			HasPending(Target, static_cast<std::uint8_t>(ESpatialQueryCommand::Read), true))
		{
			continue;
		}
		FSpatialQueryCommandView Command;
		Command.Kind = ESpatialQueryCommand::Read;
		Command.Incarnation = Query.Mirror.Observation.Incarnation;
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialQueryCommand(Command, PayloadScratch, {}, Sizes) != ERuntimeStatus::Ready)
		{
			continue;
		}
		if (SendBytes(std::span{PayloadScratch}.first(Sizes.PayloadBytes), true, static_cast<std::uint8_t>(Command.Kind), Target, 0))
		{
			QueryCursor = (Index + 1) % static_cast<std::uint32_t>(Queries.size());
			bTileObservationFirst = true;
			return true;
		}
	}
	return TryTiles();
}
void FSpatialClientState::Apply(FSpatialClientPending& Item, const FSpatialCommandReply& Reply, FSpatialClientResult Result) noexcept
{
	if (!Valid(Item.Target))
	{
		return;
	}
	auto& Tile = Tiles[Item.Target.Slot];
	auto& Mirror = Tile.Mirror;
	if (Result.Status == ESpatialClientStatus::Ready && (Reply.Tile.Key != Tile.Definition.InitialRevision.Key || !Reply.Tile.Incarnation ||
														 (Mirror.bRegistered && Reply.Tile.Incarnation != Mirror.Observation.Incarnation)))
	{
		Result.Status = ESpatialClientStatus::ProtocolFailure;
	}
	if (Item.Operation >= Mirror.LastOperation || !Mirror.LastOperation)
	{
		Mirror.LastResult = Result;
		Mirror.LastOperation = Item.Operation;
	}
	if (Item.Kind == static_cast<std::uint8_t>(ESpatialCommand::Retire) &&
		(Result.Status == ESpatialClientStatus::Ready || Reply.Result.Status == ERuntimeStatus::StaleSpatialTile))
	{
		Tile = {};
		TileMailboxes[Item.Target.Slot].store(0, std::memory_order_release);
		return;
	}
	if (Result.Status != ESpatialClientStatus::Ready)
	{
		return;
	}
	if (Reply.Tile.Tick >= Mirror.Observation.Tick)
	{
		Mirror.Observation = Reply.Tile;
	}
	if (Item.Kind == static_cast<std::uint8_t>(ESpatialCommand::Register))
	{
		Mirror.bRegistered = true;
	}
}
void FSpatialClientState::Apply(FSpatialClientPending& Item, const FSpatialQueryCommandReply& Reply, FSpatialClientResult Result) noexcept
{
	if (!Valid(Item.Target))
	{
		return;
	}
	auto& Query = Queries[Item.Target.Slot];
	auto& Mirror = Query.Mirror;
	if (Result.Status == ESpatialClientStatus::Ready && (Reply.Query.Sequence != Query.Ordinal || !Reply.Query.Incarnation ||
														 (Mirror.bSubmitted && Reply.Query.Incarnation != Mirror.Observation.Incarnation)))
	{
		Result.Status = ESpatialClientStatus::ProtocolFailure;
	}
	if (Item.Operation >= Mirror.LastOperation || !Mirror.LastOperation)
	{
		Mirror.LastResult = Result;
		Mirror.LastOperation = Item.Operation;
	}
	if (Item.Kind == static_cast<std::uint8_t>(ESpatialQueryCommand::Release) &&
		(Result.Status == ESpatialClientStatus::Ready || Reply.Result.Status == ERuntimeStatus::StaleSpatialQuery))
	{
		Query = {};
		QueryMailboxes[Item.Target.Slot].store(0, std::memory_order_release);
		return;
	}
	if (Result.Status != ESpatialClientStatus::Ready)
	{
		return;
	}
	if (Reply.Query.Tick >= Mirror.Observation.Tick)
	{
		Mirror.Observation = Reply.Query;
	}
	if (Item.Kind == static_cast<std::uint8_t>(ESpatialQueryCommand::Submit))
	{
		Mirror.bSubmitted = true;
	}
}
void FSpatialClientState::Receive(FSpatialClientProgress& Progress) noexcept
{
	const auto Received = Ports.Replies.TryReceive(ReplyScratch);
	if (Received == AITransport::ETransportStatus::Closed)
	{
		Close();
		return;
	}
	if (Received != AITransport::ETransportStatus::Success)
	{
		return;
	}
	++Progress.Received;
	FSpatialClientPending* Found = nullptr;
	for (auto& Item : Pending)
	{
		if (Item.bUsed && Item.Ticket == ReplyScratch.Metadata.Ticket && Item.Sequence == ReplyScratch.Metadata.Sequence)
		{
			Found = &Item;
			break;
		}
	}
	if (!Found)
	{
		ReplyScratch.Snapshot.Reset();
		++Progress.StaleReplies;
		return;
	}
	auto Item = *Found;
	Found->bUsed = false;
	FSpatialClientResult Result;
	Result.Operation = Item.Operation;
	Result.Outcome = ReplyScratch.Completion.Outcome;
	const bool bSnapshot = ReplyScratch.Snapshot.IsValid();
	ReplyScratch.Snapshot.Reset();
	if (bSnapshot)
	{
		Result.Status = ESpatialClientStatus::ProtocolFailure;
	}
	else if (Result.Outcome != AITransport::ERequestOutcome::Completed)
	{
		Result.Status = ESpatialClientStatus::RequestFailed;
	}
	const auto Expected =
		Item.bQuery ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::Reply) : static_cast<std::uint32_t>(ESpatialWireSchema::Reply);
	FSpatialCommandReply TileReply;
	FSpatialQueryCommandReply QueryReply;
	if (Result.Status == ESpatialClientStatus::Ready)
	{
		const auto Decoded = Item.bQuery ? DecodeSpatialQueryReply(ReplyScratch.GetPayload(), QueryReply)
										 : DecodeSpatialReply(ReplyScratch.GetPayload(), TileReply);
		const auto Kind = Item.bQuery ? static_cast<std::uint8_t>(QueryReply.Kind) : static_cast<std::uint8_t>(TileReply.Kind);
		const auto Tick = Item.bQuery ? QueryReply.Tick : TileReply.Tick;
		if (ReplyScratch.Completion.Schema != Expected || Decoded != ERuntimeStatus::Ready || Kind != Item.Kind ||
			Tick != ReplyScratch.Completion.CompletionTick)
		{
			Result.Status = ESpatialClientStatus::ProtocolFailure;
		}
		else
		{
			Result.Server = Item.bQuery ? QueryReply.Result : TileReply.Result;
			if (Result.Server.Status != ERuntimeStatus::Ready)
			{
				Result.Status = ESpatialClientStatus::RequestFailed;
			}
		}
	}
	if (Result.Status == ESpatialClientStatus::Ready && Item.Transfer == SpatialClientNoSlot && Valid(Item.Target))
	{
		if (Item.bQuery)
		{
			const auto& Query = Queries[Item.Target.Slot];
			if (!QueryReply.Query.Incarnation || QueryReply.Query.Sequence != Query.Ordinal ||
				(Query.Mirror.bSubmitted && QueryReply.Query.Incarnation != Query.Mirror.Observation.Incarnation))
			{
				Result.Status = ESpatialClientStatus::ProtocolFailure;
			}
		}
		else
		{
			const auto& Tile = Tiles[Item.Target.Slot];
			if (!TileReply.Tile.Incarnation || TileReply.Tile.Key != Tile.Definition.InitialRevision.Key ||
				(Tile.Mirror.bRegistered && TileReply.Tile.Incarnation != Tile.Mirror.Observation.Incarnation))
			{
				Result.Status = ESpatialClientStatus::ProtocolFailure;
			}
		}
	}
	if (Result.Status == ESpatialClientStatus::ProtocolFailure)
	{
		++Progress.ProtocolFailures;
	}
	if (Item.Transfer != SpatialClientNoSlot)
	{
		if (Item.bQuery)
		{
			TransferReply(Item, QueryReply.Pin, QueryReply.TotalBytes, QueryReply.Offset, QueryReply.Chunk, QueryReply.Query.Revision,
						  Result);
		}
		else
		{
			TransferReply(Item, TileReply.Pin, TileReply.TotalBytes, TileReply.Offset, TileReply.Chunk, TileReply.Tile.Requested, Result);
		}
	}
	else if (Item.bQuery)
	{
		Apply(Item, QueryReply, Result);
	}
	else
	{
		Apply(Item, TileReply, Result);
	}
	if (Result.Status == ESpatialClientStatus::ProtocolFailure && Item.Transfer == SpatialClientNoSlot &&
		((Item.bQuery && Item.Kind == static_cast<std::uint8_t>(ESpatialQueryCommand::Submit)) ||
		 (!Item.bQuery && Item.Kind == static_cast<std::uint8_t>(ESpatialCommand::Register))))
	{
		// A corrupt creation acknowledgment leaves no trusted incarnation for reliable targeted cleanup.
		Close();
	}
}
} // namespace Nexus::AIRuntime
