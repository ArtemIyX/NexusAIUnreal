#include "AIRuntime/SpatialClientSession.h"
#include "SpatialClientState.h"

namespace Nexus::AIRuntime
{
FSpatialClientResult FSpatialClientState::StartTransfer(FSpatialClientTarget Target, ESpatialClientArtifact Kind,
														std::uint64_t Operation) noexcept
{
	for (const auto& Transfer : SpatialClientItems(Transfers))
	{
		if (Transfer.bUsed && Transfer.Target == Target && Transfer.Kind == Kind)
		{
			return {ESpatialClientStatus::Pending};
		}
	}
	std::uint32_t Free = SpatialClientNoSlot, Artifact = SpatialClientNoSlot;
	for (std::uint32_t Index = 0; Index < Transfers.size(); ++Index)
	{
		if (!Transfers[Index].bUsed)
		{
			Free = Index;
			break;
		}
	}
	for (std::uint32_t Index = 0; Index < Artifacts.size(); ++Index)
	{
		if (!Artifacts[Index].bReserved && Artifacts[Index].Value.IsUnique())
		{
			Artifact = Index;
			break;
		}
	}
	if (Free == SpatialClientNoSlot || Artifact == SpatialClientNoSlot)
	{
		return {ESpatialClientStatus::Full};
	}
	auto& Transfer = Transfers[Free];
	Transfer = {};
	Transfer.Target = Target;
	Transfer.Kind = Kind;
	Transfer.Operation = Operation;
	Transfer.Artifact = Artifact;
	Transfer.bUsed = true;
	Transfer.Revision = Target.bQuery ? Queries[Target.Slot].Mirror.Observation.Revision : Tiles[Target.Slot].Mirror.Observation.Requested;
	if (Target.bQuery)
	{
		Transfer.Query = Queries[Target.Slot].Mirror.Observation;
	}
	Artifacts[Artifact].bReserved = true;
	Artifacts[Artifact].Value->bSealed = false;
	Artifacts[Artifact].Value->ByteCount = 0;
	return {ESpatialClientStatus::Queued, {}, AITransport::ERequestOutcome::Completed, Operation};
}
FSpatialClientResult FSpatialClientSession::TryReadPublication(FSpatialClientTileToken Tile, ESpatialPublication Kind) noexcept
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
	if (Kind > ESpatialPublication::Terrain)
	{
		return {ESpatialClientStatus::InvalidInput};
	}
	if (!State->Tiles[Tile.Slot].Mirror.bRegistered)
	{
		return {ESpatialClientStatus::Pending};
	}
	if (NextOperation == UINT64_MAX)
	{
		return {ESpatialClientStatus::IdentityExhausted};
	}
	const auto Result = State->StartTransfer(
		Target, Kind == ESpatialPublication::Cover ? ESpatialClientArtifact::Cover : ESpatialClientArtifact::Terrain, NextOperation);
	if (Result.Status == ESpatialClientStatus::Queued)
	{
		++NextOperation;
	}
	return Result;
}
FSpatialClientResult FSpatialClientSession::AcquireOwnedPublication(FSpatialClientTileToken Tile, ESpatialPublication Kind,
																	FSpatialClientArtifactLease& Out) const noexcept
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
	if (Kind > ESpatialPublication::Terrain)
	{
		return {ESpatialClientStatus::InvalidInput};
	}
	if (Tile.Session != Identity || !State->Valid({Tile.Generation, Tile.Slot, false}) ||
		State->Retiring({Tile.Generation, Tile.Slot, false}))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	const auto& Lease = State->Tiles[Tile.Slot].Publications[static_cast<std::size_t>(Kind)];
	if (!Lease)
	{
		return {ESpatialClientStatus::Pending};
	}
	Out = Lease;
	return {};
}
FSpatialClientResult FSpatialClientSession::AcquireOwnedResult(FSpatialClientQueryToken Query,
															   FSpatialClientArtifactLease& Out) const noexcept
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
	if (Query.Session != Identity || !State->Valid({Query.Generation, Query.Slot, true}) ||
		State->Retiring({Query.Generation, Query.Slot, true}))
	{
		return {ESpatialClientStatus::StaleToken};
	}
	const auto& Record = State->Queries[Query.Slot];
	const auto& Lease = Record.Artifact;
	if (!Lease)
	{
		return Record.bReadbackFailed ? Record.ReadbackFailure : FSpatialClientResult{ESpatialClientStatus::Pending};
	}
	Out = Lease;
	return {};
}
bool FSpatialClientState::Readback() noexcept
{
	for (std::uint32_t Count = 0; Count < Transfers.size(); ++Count)
	{
		const auto Index = (TransferCursor + Count) % static_cast<std::uint32_t>(Transfers.size());
		auto& Transfer = Transfers[Index];
		if (!Transfer.bUsed || Transfer.bPending)
		{
			continue;
		}
		const bool bRelease = Transfer.bCancelled || Transfer.bFinished || Transfer.bFailed;
		if (bRelease && !Transfer.Pin.Generation)
		{
			Artifacts[Transfer.Artifact].bReserved = false;
			Transfer = {};
			continue;
		}
		FSpatialCommandSizes Sizes;
		std::uint8_t Kind = 0;
		const bool bQuery = Transfer.Kind == ESpatialClientArtifact::Query;
		ERuntimeStatus Encoded;
		if (bQuery)
		{
			FSpatialQueryCommandView Command;
			Command.Kind = bRelease					 ? ESpatialQueryCommand::ReleasePin
						   : Transfer.Pin.Generation ? ESpatialQueryCommand::ReadChunk
													 : ESpatialQueryCommand::PinResult;
			Command.Pin = Transfer.Pin.Generation;
			Command.Incarnation = Transfer.Query.Incarnation;
			Command.Offset = Transfer.Offset;
			Command.Length = SpatialQueryMaxChunkBytes;
			Encoded = EncodeSpatialQueryCommand(Command, PayloadScratch, {}, Sizes);
			Kind = static_cast<std::uint8_t>(Command.Kind);
		}
		else
		{
			FSpatialCommandView Command;
			Command.Kind = bRelease					 ? ESpatialCommand::Release
						   : Transfer.Pin.Generation ? ESpatialCommand::ReadChunk
													 : ESpatialCommand::Pin;
			Command.Pin = Transfer.Pin.Generation;
			Command.Offset = Transfer.Offset;
			Command.Length = SpatialQueryMaxChunkBytes;
			Command.Revision = Transfer.Revision;
			Command.Publication =
				Transfer.Kind == ESpatialClientArtifact::Cover ? ESpatialPublication::Cover : ESpatialPublication::Terrain;
			if (Valid(Transfer.Target))
			{
				Command.Tile = Tiles[Transfer.Target.Slot].Mirror.Observation.Key;
				Command.Incarnation = Tiles[Transfer.Target.Slot].Mirror.Observation.Incarnation;
			}
			Encoded = EncodeSpatialCommand(Command, PayloadScratch, {}, Sizes);
			Kind = static_cast<std::uint8_t>(Command.Kind);
		}
		if (Encoded != ERuntimeStatus::Ready)
		{
			FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
			continue;
		}
		if (!SendBytes(std::span{PayloadScratch}.first(Sizes.PayloadBytes), bQuery, Kind, Transfer.Target, Transfer.Operation, Index))
		{
			continue;
		}
		Transfer.bPending = true;
		Transfer.Requested = SpatialQueryMaxChunkBytes;
		TransferCursor = (Index + 1) % static_cast<std::uint32_t>(Transfers.size());
		return true;
	}
	return false;
}
void FSpatialClientState::FailTransfer(FSpatialClientTransfer& Transfer, FSpatialClientResult Result) noexcept
{
	Transfer.bFailed = true;
	if (Valid(Transfer.Target))
	{
		if (Transfer.Target.bQuery)
		{
			auto& Query = Queries[Transfer.Target.Slot];
			if (!Query.bReadbackFailed)
			{
				Query.ReadbackFailure = Result;
				Query.bReadbackFailed = true;
			}
			Query.Mirror.LastResult = Query.ReadbackFailure;
		}
		else
		{
			Tiles[Transfer.Target.Slot].Mirror.LastResult = Result;
		}
	}
}
void FSpatialClientState::PublishTransfer(FSpatialClientTransfer& Transfer) noexcept
{
	auto& Artifact = Artifacts[Transfer.Artifact].Value;
	if (!Artifact->Seal(Transfer.Kind, Transfer.Total))
	{
		FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
		return;
	}
	if (Transfer.Kind == ESpatialClientArtifact::Query)
	{
		const auto& View = Artifact->QueryView;
		if (View.Revision != Transfer.Query.Revision || View.TerrainRevision != Transfer.Query.TerrainRevision ||
			View.Exposure != Transfer.Query.Exposure || View.DefinitionId != Transfer.Query.DefinitionId ||
			View.DefinitionRevision != Transfer.Query.DefinitionRevision)
		{
			FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
			return;
		}
	}
	else if ((Transfer.Kind == ESpatialClientArtifact::Cover ? Artifact->CoverView.Revision : Artifact->TerrainView.Source) !=
			 Transfer.Revision)
	{
		FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
		return;
	}
	if (!Transfer.bCancelled && Valid(Transfer.Target) && !Retiring(Transfer.Target))
	{
		if (Transfer.Target.bQuery)
		{
			Queries[Transfer.Target.Slot].Artifact = Artifact;
			Queries[Transfer.Target.Slot].Mirror.bResultReady = true;
		}
		else
		{
			Tiles[Transfer.Target.Slot].Publications[Transfer.Kind == ESpatialClientArtifact::Cover ? 0 : 1] = Artifact;
			Tiles[Transfer.Target.Slot].Mirror.LastResult = {
				ESpatialClientStatus::Ready, {}, AITransport::ERequestOutcome::Completed, Transfer.Operation};
		}
	}
	Transfer.bFinished = true;
}
void FSpatialClientState::TransferReply(FSpatialClientPending& Item, FSpatialPublicationPin Pin, std::uint32_t Total, std::uint32_t Offset,
										std::span<const std::byte> Chunk, Spatial::FSpatialRevision Revision,
										FSpatialClientResult Result) noexcept
{
	if (Item.Transfer >= Transfers.size())
	{
		return;
	}
	auto& Transfer = Transfers[Item.Transfer];
	if (!Transfer.bUsed || Transfer.Target != Item.Target)
	{
		return;
	}
	Transfer.bPending = false;
	const bool bQuery = Transfer.Kind == ESpatialClientArtifact::Query;
	const bool bRelease = Item.Kind == (bQuery ? static_cast<std::uint8_t>(ESpatialQueryCommand::ReleasePin)
											   : static_cast<std::uint8_t>(ESpatialCommand::Release));
	const bool bPin = Item.Kind == (bQuery ? static_cast<std::uint8_t>(ESpatialQueryCommand::PinResult)
										   : static_cast<std::uint8_t>(ESpatialCommand::Pin));
	if (bRelease)
	{
		if (Result.Status == ESpatialClientStatus::Ready || Result.Server.Status == ERuntimeStatus::StaleSpatialPin)
		{
			Artifacts[Transfer.Artifact].bReserved = false;
			Transfer = {};
		}
		return;
	}
	if (Result.Status != ESpatialClientStatus::Ready)
	{
		FailTransfer(Transfer, Result);
		return;
	}
	const auto Binding = Ports.Requests.GetBinding();
	const FProviderPeerKey Expected{Binding.Requester.Id, Binding.Requester.Generation, Binding.Pair.Generation};
	if (Pin.Source != Expected || !Pin.Generation || (bPin && Revision != Transfer.Revision))
	{
		FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
		// An untrusted pin reply cannot identify a safe release target; closing the source retires all of its pins.
		if (bPin)
		{
			Close();
		}
		return;
	}
	const auto Bound = Transfer.Kind == ESpatialClientArtifact::Query	? SpatialQueryMaxArtifactBytes
					   : Transfer.Kind == ESpatialClientArtifact::Cover ? Spatial::FSpatialCoverArtifactCodec::MaxEncodedBytes
																		: Spatial::FSpatialTerrainArtifactCodec::MaxEncodedBytes;
	if (bPin)
	{
		Transfer.Pin = Pin;
		if (!Chunk.empty() || Offset != 0 || Total > Bound || (bQuery && Total == 0))
		{
			FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
			return;
		}
		Transfer.Total = Total;
		return;
	}
	if (Pin != Transfer.Pin || Total == 0 || Total > Bound || (Transfer.Total && Transfer.Total != Total) || Offset != Transfer.Offset ||
		Chunk.empty() || Chunk.size() > Transfer.Requested || Offset > Total || Chunk.size() > Total - Offset)
	{
		FailTransfer(Transfer, {ESpatialClientStatus::ProtocolFailure});
		return;
	}
	Transfer.Total = Total;
	if (!Transfer.bCancelled)
	{
		std::copy(Chunk.begin(), Chunk.end(), Artifacts[Transfer.Artifact].Value->Bytes.begin() + Offset);
	}
	Transfer.Offset += static_cast<std::uint32_t>(Chunk.size());
	if (Transfer.Offset == Total && !Transfer.bCancelled)
	{
		PublishTransfer(Transfer);
	}
}
} // namespace Nexus::AIRuntime
