#include "AIRuntime/SpatialClientSession.h"
#include "SpatialClientState.h"

namespace Nexus::AIRuntime
{
FSpatialClientResult FSpatialClientState::Enqueue(const FSpatialCommandView& Command, FSpatialClientTarget Target, std::uint64_t Operation,
												  bool bNeedsTile) noexcept
{
	for (auto& Item : SpatialClientItems(Outbox))
	{
		if (Item.bUsed)
		{
			continue;
		}
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialCommand(Command, Item.Payload, Item.Snapshot, Sizes) != ERuntimeStatus::Ready)
		{
			return {ESpatialClientStatus::InvalidInput};
		}
		Item.Sizes = Sizes;
		Item.Target = Target;
		Item.Operation = Operation;
		Item.Kind = static_cast<std::uint8_t>(Command.Kind);
		Item.bQuery = false;
		Item.bUsed = true;
		Item.bNeedsTile = bNeedsTile;
		Item.Dependency = {};
		Item.Lane = Command.Kind == ESpatialCommand::Register || Command.Kind == ESpatialCommand::Retire ? ESpatialClientLane::Lifecycle
																										 : ESpatialClientLane::Mutation;
		return {ESpatialClientStatus::Queued, {}, AITransport::ERequestOutcome::Completed, Operation};
	}
	return {ESpatialClientStatus::Full};
}
FSpatialClientResult FSpatialClientState::Enqueue(const FSpatialQueryCommandView& Command, FSpatialClientTarget Target,
												  std::uint64_t Operation, FSpatialClientTileToken Dependency) noexcept
{
	for (auto& Item : SpatialClientItems(Outbox))
	{
		if (Item.bUsed)
		{
			continue;
		}
		FSpatialCommandSizes Sizes;
		if (EncodeSpatialQueryCommand(Command, Item.Payload, Item.Snapshot, Sizes) != ERuntimeStatus::Ready)
		{
			return {ESpatialClientStatus::InvalidInput};
		}
		Item.Sizes = Sizes;
		Item.Target = Target;
		Item.Operation = Operation;
		Item.Kind = static_cast<std::uint8_t>(Command.Kind);
		Item.bQuery = true;
		Item.bUsed = true;
		Item.bNeedsTile = Dependency.Generation != 0;
		Item.Dependency = Dependency;
		Item.Lane = Command.Kind == ESpatialQueryCommand::Submit || Command.Kind == ESpatialQueryCommand::Cancel ||
							Command.Kind == ESpatialQueryCommand::Release
						? ESpatialClientLane::Lifecycle
						: ESpatialClientLane::Mutation;
		return {ESpatialClientStatus::Queued, {}, AITransport::ERequestOutcome::Completed, Operation};
	}
	return {ESpatialClientStatus::Full};
}
FSpatialClientResult FSpatialClientSession::TryRegisterTile(FSpatialTileDefinition Definition, FSpatialClientTileToken& Out) noexcept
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
	if (!Definition.InitialRevision.IsValid())
	{
		return {ESpatialClientStatus::InvalidInput};
	}
	if (!NextGeneration || NextGeneration > SpatialClientMaxGeneration || NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	std::uint32_t Free = SpatialClientNoSlot;
	for (std::uint32_t Index = 0; Index < State->Tiles.size(); ++Index)
	{
		if (State->Tiles[Index].bUsed && State->Tiles[Index].Definition.InitialRevision.Key == Definition.InitialRevision.Key)
		{
			return {ESpatialClientStatus::InvalidInput};
		}
		if (!State->Tiles[Index].bUsed && Free == SpatialClientNoSlot)
		{
			Free = Index;
		}
	}
	if (Free == SpatialClientNoSlot)
	{
		return {ESpatialClientStatus::Full};
	}
	FSpatialCommandView Command;
	Command.Kind = ESpatialCommand::Register;
	Command.Tile = Definition.InitialRevision.Key;
	Command.Revision = Definition.InitialRevision;
	Command.Providers = Definition.Providers;
	const auto Result = State->Enqueue(Command, {NextGeneration, Free, false}, NextOperation, false);
	if (Result.Status != ESpatialClientStatus::Queued)
	{
		return Result;
	}
	auto& Tile = State->Tiles[Free];
	Tile = {};
	Tile.bUsed = true;
	Tile.Generation = NextGeneration;
	Tile.Definition = Definition;
	Tile.Mirror.Observation.Key = Definition.InitialRevision.Key;
	TileMailboxes[Free].store(NextGeneration << 1, std::memory_order_release);
	Out = {Identity, NextGeneration++, Free};
	++NextOperation;
	return Result;
}
FSpatialClientResult FSpatialClientSession::TryRequestRevision(FSpatialClientTileToken Tile, Spatial::FSpatialRevision Revision,
															   FSpatialRequestProviders Providers) noexcept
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
	if (Tile.Session != Identity || !State->Valid(Target) || State->Retiring(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	if (NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	FSpatialCommandView Command;
	Command.Kind = ESpatialCommand::RequestRevision;
	Command.Tile = State->Tiles[Tile.Slot].Definition.InitialRevision.Key;
	Command.Incarnation = 1;
	Command.Revision = Revision;
	Command.Providers = Providers;
	const auto Result = State->Enqueue(Command, Target, NextOperation);
	if (Result.Status == ESpatialClientStatus::Queued)
	{
		++NextOperation;
	}
	return Result;
}
FSpatialClientResult FSpatialClientSession::TryQueueTerrain(FSpatialClientTileToken Tile, Spatial::FSpatialRevision Revision,
															Spatial::FSpatialTerrainGrid Grid,
															std::span<const Spatial::FSpatialTerrainSample> Samples) noexcept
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
	if (Tile.Session != Identity || !State->Valid(Target) || State->Retiring(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	if (NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	FSpatialCommandView Command;
	Command.Kind = ESpatialCommand::QueueTerrain;
	Command.Tile = State->Tiles[Tile.Slot].Definition.InitialRevision.Key;
	Command.Incarnation = 1;
	Command.Revision = Revision;
	Command.Grid = Grid;
	Command.Samples = Samples;
	const auto Result = State->Enqueue(Command, Target, NextOperation);
	if (Result.Status == ESpatialClientStatus::Queued)
	{
		++NextOperation;
	}
	return Result;
}
FSpatialClientResult FSpatialClientSession::TrySubmitQuery(FSpatialClientTileToken Tile, const FSpatialRuntimeQueryRequest& Request,
														   FSpatialClientQueryToken& Out) noexcept
{
	return SubmitQuery(Tile, true, Request, Out);
}
FSpatialClientResult FSpatialClientSession::TrySubmitQuery(const FSpatialRuntimeQueryRequest& Request,
														   FSpatialClientQueryToken& Out) noexcept
{
	return SubmitQuery({}, false, Request, Out);
}
FSpatialClientResult FSpatialClientSession::SubmitQuery(FSpatialClientTileToken Tile, bool bHasTile,
														const FSpatialRuntimeQueryRequest& Request, FSpatialClientQueryToken& Out) noexcept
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
	if (Request.Sequence != 0 || Request.Tile.World != 0 || Request.Tile.Tile != 0 || Request.TileIncarnation != 0 ||
		(!bHasTile && (Request.Source != ESpatialQueryInputSource::NavigationFallback || Request.Overwatch.has_value())))
	{
		return {ESpatialClientStatus::InvalidInput};
	}
	if (bHasTile && (Tile.Session != Identity || !State->Valid({Tile.Generation, Tile.Slot, false}) ||
					 State->Retiring({Tile.Generation, Tile.Slot, false})))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	if (!NextGeneration || NextGeneration > SpatialClientMaxGeneration || NextOperation == UINT64_MAX || NextQueryOrdinal == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	std::uint32_t Free = SpatialClientNoSlot;
	for (std::uint32_t Index = 0; Index < State->Queries.size(); ++Index)
	{
		if (!State->Queries[Index].bUsed)
		{
			Free = Index;
			break;
		}
	}
	if (Free == SpatialClientNoSlot)
	{
		return {ESpatialClientStatus::Full};
	}
	FSpatialQueryCommandView Command;
	Command.Kind = ESpatialQueryCommand::Submit;
	Command.Query = Request;
	Command.Query.Sequence = NextQueryOrdinal;
	if (bHasTile)
	{
		Command.Query.Tile = State->Tiles[Tile.Slot].Definition.InitialRevision.Key;
		Command.Query.TileIncarnation = 1;
	}
	const auto Result = State->Enqueue(Command, {NextGeneration, Free, true}, NextOperation, bHasTile ? Tile : FSpatialClientTileToken{});
	if (Result.Status != ESpatialClientStatus::Queued)
	{
		return Result;
	}
	auto& Query = State->Queries[Free];
	Query = {};
	Query.bUsed = true;
	Query.Generation = NextGeneration;
	Query.Ordinal = NextQueryOrdinal++;
	Query.Mirror.Observation.Sequence = Query.Ordinal;
	QueryMailboxes[Free].store(NextGeneration << 1, std::memory_order_release);
	Out = {Identity, NextGeneration++, Free};
	++NextOperation;
	return Result;
}
FSpatialClientResult FSpatialClientSession::TryReadQuery(FSpatialClientQueryToken Query) noexcept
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
	if (Query.Session != Identity || !State->Valid(Target) || State->Retiring(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	const auto& Record = State->Queries[Query.Slot];
	if (!Record.Mirror.bSubmitted)
	{
		return {ESpatialClientStatus::Pending};
	}
	if (Record.Mirror.Observation.Status == Spatial::ESpatialStatus::Ready ||
		Record.Mirror.Observation.Status == Spatial::ESpatialStatus::Empty)
	{
		return {};
	}
	if (State->HasPending(Target, static_cast<std::uint8_t>(ESpatialQueryCommand::Read), true))
	{
		return {ESpatialClientStatus::Pending};
	}
	if (NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	FSpatialQueryCommandView Command;
	Command.Kind = ESpatialQueryCommand::Read;
	Command.Incarnation = State->Queries[Query.Slot].Mirror.Observation.Incarnation;
	const auto Result = State->Enqueue(Command, Target, NextOperation);
	if (Result.Status == ESpatialClientStatus::Queued)
	{
		++NextOperation;
	}
	return Result;
}
FSpatialClientResult FSpatialClientSession::TryCancelQuery(FSpatialClientQueryToken Query) noexcept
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
	if (Query.Session != Identity || !State->Valid(Target) || State->Retiring(Target))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	if (!State->Queries[Query.Slot].Mirror.bSubmitted)
	{
		return {ESpatialClientStatus::Pending};
	}
	if (NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	FSpatialQueryCommandView Command;
	Command.Kind = ESpatialQueryCommand::Cancel;
	Command.Incarnation = State->Queries[Query.Slot].Mirror.Observation.Incarnation;
	const auto Result = State->Enqueue(Command, Target, NextOperation);
	if (Result.Status == ESpatialClientStatus::Queued)
	{
		++NextOperation;
	}
	return Result;
}
bool FSpatialClientState::SendBytes(std::span<const std::byte> Bytes, bool bQuery, std::uint8_t Kind, FSpatialClientTarget Target,
									std::uint64_t Operation, std::uint32_t Transfer, const AITransport::FSnapshotLease* Snapshot) noexcept
{
	if (Sequence == UINT64_MAX)
	{
		return false;
	}
	for (auto& Item : SpatialClientItems(Pending))
	{
		if (Item.bUsed)
		{
			continue;
		}
		AITransport::FRequestTicket Ticket;
		const AITransport::FRequestSubmission Submission{Sequence + 1, 0, SpatialStageId,
														 bQuery ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::Command)
																: static_cast<std::uint32_t>(ESpatialWireSchema::Command),
														 Bytes};
		const auto Status = Ports.Requests.TryRequest(Submission, Snapshot, Ticket);
		if (Status == AITransport::ETransportStatus::Closed)
		{
			Close();
			return false;
		}
		if (Status != AITransport::ETransportStatus::Success)
		{
			return false;
		}
		Item = {Ticket, Target, ++Sequence, Operation, Transfer, Kind, bQuery, true};
		if (Transfer == SpatialClientNoSlot && Valid(Target))
		{
			if (bQuery && Kind == static_cast<std::uint8_t>(ESpatialQueryCommand::Submit))
			{
				Queries[Target.Slot].bSubmitSent = true;
			}
			if (!bQuery && Kind == static_cast<std::uint8_t>(ESpatialCommand::Register))
			{
				Tiles[Target.Slot].bRegisterSent = true;
			}
		}
		return true;
	}
	return false;
}
bool FSpatialClientState::SendCleanup() noexcept
{
	const auto Count = static_cast<std::uint32_t>(Tiles.size() + Queries.size());
	for (std::uint32_t Offset = 0; Offset < Count; ++Offset)
	{
		const auto Index = (CleanupCursor + Offset) % Count;
		const bool bQuery = Index >= Tiles.size();
		const auto Slot = bQuery ? Index - static_cast<std::uint32_t>(Tiles.size()) : Index;
		const FSpatialClientTarget Target{bQuery ? Queries[Slot].Generation : Tiles[Slot].Generation, Slot, bQuery};
		if (!Valid(Target) || !Retiring(Target))
		{
			continue;
		}
		FSpatialCommandSizes Sizes;
		std::uint8_t Kind = 0;
		if (bQuery)
		{
			const auto& Query = Queries[Slot];
			if (!Query.Mirror.bSubmitted || HasPending(Target, static_cast<std::uint8_t>(ESpatialQueryCommand::Release), true))
			{
				continue;
			}
			bool bTransfer = false;
			for (const auto& Transfer : SpatialClientItems(Transfers))
			{
				bTransfer |= Transfer.bUsed && Transfer.Target == Target;
			}
			if (bTransfer)
			{
				continue;
			}
			FSpatialQueryCommandView Command;
			Command.Kind = ESpatialQueryCommand::Release;
			Command.Incarnation = Query.Mirror.Observation.Incarnation;
			if (EncodeSpatialQueryCommand(Command, PayloadScratch, {}, Sizes) != ERuntimeStatus::Ready)
			{
				continue;
			}
			Kind = static_cast<std::uint8_t>(Command.Kind);
		}
		else
		{
			const auto& Tile = Tiles[Slot];
			if (!Tile.Mirror.bRegistered || HasPending(Target, static_cast<std::uint8_t>(ESpatialCommand::Retire), false))
			{
				continue;
			}
			FSpatialCommandView Command;
			Command.Kind = ESpatialCommand::Retire;
			Command.Tile = Tile.Mirror.Observation.Key;
			Command.Incarnation = Tile.Mirror.Observation.Incarnation;
			if (EncodeSpatialCommand(Command, PayloadScratch, {}, Sizes) != ERuntimeStatus::Ready)
			{
				continue;
			}
			Kind = static_cast<std::uint8_t>(Command.Kind);
		}
		if (SendBytes(std::span{PayloadScratch}.first(Sizes.PayloadBytes), bQuery, Kind, Target, 0))
		{
			CleanupCursor = (Index + 1) % Count;
			return true;
		}
	}
	return false;
}
bool FSpatialClientState::Send(ESpatialClientLane Lane) noexcept
{
	if (Lane == ESpatialClientLane::Lifecycle && SendCleanup())
	{
		return true;
	}
	if (Lane == ESpatialClientLane::Mutation && PendingCount() >= (Config.MaxPending > 1 ? Config.MaxPending - 1 : 1))
	{
		return false;
	}
	auto& Cursor = CommandCursors[static_cast<std::size_t>(Lane)];
	for (std::uint32_t Offset = 0; Offset < Outbox.size(); ++Offset)
	{
		const auto Index = (Cursor + Offset) % static_cast<std::uint32_t>(Outbox.size());
		auto& Item = Outbox[Index];
		if (!Item.bUsed || Item.Lane != Lane || !Valid(Item.Target))
		{
			continue;
		}
		bool bEarlier = false;
		for (const auto& Other : SpatialClientItems(Outbox))
		{
			bEarlier |= Other.bUsed && Other.Target == Item.Target && Other.Operation < Item.Operation;
		}
		if (bEarlier)
		{
			continue;
		}
		if (Item.bNeedsTile)
		{
			const auto Slot = Item.bQuery ? Item.Dependency.Slot : Item.Target.Slot;
			const auto Generation = Item.bQuery ? Item.Dependency.Generation : Item.Target.Generation;
			if (!Valid({Generation, Slot, false}) || !Tiles[Slot].Mirror.bRegistered)
			{
				continue;
			}
			if (Item.bQuery)
			{
				FSpatialQueryCommandView Value;
				if (DecodeSpatialQueryCommand(std::span{Item.Payload}.first(Item.Sizes.PayloadBytes),
											  std::span{Item.Snapshot}.first(Item.Sizes.SnapshotBytes), QueryScratch,
											  Value) != ERuntimeStatus::Ready)
				{
					continue;
				}
				Value.Query.TileIncarnation = Tiles[Slot].Mirror.Observation.Incarnation;
				if (EncodeSpatialQueryCommand(Value, Item.Payload, Item.Snapshot, Item.Sizes) != ERuntimeStatus::Ready)
				{
					continue;
				}
			}
			else
			{
				FSpatialCommandView Value;
				if (DecodeSpatialCommand(std::span{Item.Payload}.first(Item.Sizes.PayloadBytes),
										 std::span{Item.Snapshot}.first(Item.Sizes.SnapshotBytes), TileScratch,
										 Value) != ERuntimeStatus::Ready)
				{
					continue;
				}
				Value.Incarnation = Tiles[Slot].Mirror.Observation.Incarnation;
				if (EncodeSpatialCommand(Value, Item.Payload, Item.Snapshot, Item.Sizes) != ERuntimeStatus::Ready)
				{
					continue;
				}
			}
			Item.bNeedsTile = false;
		}
		if (Item.Sizes.SnapshotBytes)
		{
			if (RetryCommand != SpatialClientNoSlot && RetryCommand != Index)
			{
				continue;
			}
			if (RetryCommand == SpatialClientNoSlot)
			{
				if (SnapshotRevision == UINT64_MAX)
				{
					continue;
				}
				const auto Schema = Item.bQuery ? static_cast<std::uint32_t>(ESpatialQueryWireSchema::Input)
												: static_cast<std::uint32_t>(ESpatialWireSchema::Terrain);
				const auto Status =
					Snapshots.TryPublish(Schema, SnapshotRevision + 1, std::span{Item.Snapshot}.first(Item.Sizes.SnapshotBytes));
				if (Status != AITransport::ETransportStatus::Success)
				{
					continue;
				}
				++SnapshotRevision;
				if (Snapshots.TryAcquireLatest(RetrySnapshot) != AITransport::ETransportStatus::Success)
				{
					continue;
				}
				RetryCommand = Index;
			}
		}
		if (!SendBytes(std::span{Item.Payload}.first(Item.Sizes.PayloadBytes), Item.bQuery, Item.Kind, Item.Target, Item.Operation,
					   SpatialClientNoSlot, Item.Sizes.SnapshotBytes ? &RetrySnapshot : nullptr))
		{
			continue;
		}
		Cursor = (Index + 1) % static_cast<std::uint32_t>(Outbox.size());
		Item.bUsed = false;
		if (RetryCommand == Index)
		{
			RetrySnapshot.Reset();
			RetryCommand = SpatialClientNoSlot;
		}
		return true;
	}
	return false;
}
} // namespace Nexus::AIRuntime
