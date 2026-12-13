#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "RuntimeSpatialWire.h"

#include <algorithm>

namespace Nexus::AIRuntime
{
using namespace SpatialWire;
namespace { constexpr std::size_t MaxSpatialCommandBytes = 4096; }
ERuntimeStatus EncodeSpatialCommand(const FSpatialCommandView& Command, std::span<std::byte> Payload,
	std::span<std::byte> Snapshot, FSpatialCommandSizes& Out) noexcept
{
	if (!Valid(Command)) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialCommandSizes Size{CommandHeaderBytes, 0};
	if (Command.Kind == ESpatialCommand::QueueTerrain) { Size.SnapshotBytes = 40 + 9 * Command.Samples.size(); }
	if (Command.Kind == ESpatialCommand::ProviderResult)
	{
		if (Command.Result.size() > MaxSpatialCommandBytes - CommandHeaderBytes - 2) { return ERuntimeStatus::CapacityExceeded; }
		Size.PayloadBytes += 2 + Command.Result.size();
	}
	if (Payload.size() < Size.PayloadBytes || Snapshot.size() < Size.SnapshotBytes || Size.PayloadBytes > MaxSpatialCommandBytes) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Payload};
	W.Put(SpatialProtocolVersion, 2); W.Put(static_cast<std::uint8_t>(Command.Kind), 1);
	W.Put(Command.Tile.World, 8); W.Put(Command.Tile.Tile, 8); W.Put(Command.Incarnation, 8); W.Revision(Command.Revision);
	W.Put(Command.Providers.ProjectionProvider, 8); W.Put(Command.Providers.SolidRayProvider, 8);
	W.Put(Command.Provider, 8); W.Put(Command.bActivate, 1); W.Put(Command.bReplace, 1); W.Key(Command.ProviderKey);
	W.Put(Command.Capability, 8); W.Put(Command.ProviderSchema, 4); W.Put(static_cast<std::uint8_t>(Command.Outcome), 1);
	W.Put(static_cast<std::uint8_t>(Command.Publication), 1); W.Put(Command.Pin, 8); W.Put(Command.Offset, 4); W.Put(Command.Length, 2);
	if (Command.Kind == ESpatialCommand::ProviderResult)
	{
		W.Put(Command.Result.size(), 2);
		std::copy(Command.Result.begin(), Command.Result.end(), Payload.begin() + W.Offset);
	}
	if (Command.Kind == ESpatialCommand::QueueTerrain)
	{
		FWriter S{Snapshot};
		S.Real(Command.Grid.OriginX); S.Real(Command.Grid.OriginY); S.Real(Command.Grid.CellSize); S.Real(Command.Grid.HorizonRange);
		S.Put(Command.Grid.Width, 2); S.Put(Command.Grid.Height, 2); S.Put(Command.Samples.size(), 4);
		for (const auto& Sample : Command.Samples) { S.Real(Sample.bHasHeight ? Sample.Height : 0.0); S.Put(Sample.bHasHeight, 1); }
	}
	Out = Size;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot,
	FSpatialCommandScratch& Scratch, FSpatialCommandView& Out) noexcept
{
	if (Payload.size() > MaxSpatialCommandBytes) { return ERuntimeStatus::InvalidConfiguration; }
	FReader R{Payload};
	if (R.Get(2) != SpatialProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialCommandView Value;
	Value.Kind = static_cast<ESpatialCommand>(R.Get(1)); Value.Tile.World = R.Get(8); Value.Tile.Tile = R.Get(8);
	Value.Incarnation = R.Get(8); Value.Revision = R.Revision(); Value.Providers.ProjectionProvider = R.Get(8); Value.Providers.SolidRayProvider = R.Get(8);
	Value.Provider = R.Get(8); Value.bActivate = R.Boolean(); Value.bReplace = R.Boolean(); Value.ProviderKey = R.Key();
	Value.Capability = R.Get(8); Value.ProviderSchema = static_cast<std::uint32_t>(R.Get(4)); Value.Outcome = static_cast<EProviderStatus>(R.Get(1));
	Value.Publication = static_cast<ESpatialPublication>(R.Get(1)); Value.Pin = R.Get(8);
	Value.Offset = static_cast<std::uint32_t>(R.Get(4)); Value.Length = static_cast<std::uint16_t>(R.Get(2));
	if (Value.Kind == ESpatialCommand::ProviderResult)
	{
		const auto Count = R.Get(2);
		if (!R.bValid || Count > Payload.size() - R.Offset) { return ERuntimeStatus::InvalidConfiguration; }
		Value.Result = Payload.subspan(R.Offset, static_cast<std::size_t>(Count)); R.Offset += static_cast<std::size_t>(Count);
	}
	FSpatialCommandScratch Candidate;
	if (Value.Kind == ESpatialCommand::QueueTerrain)
	{
		FReader S{Snapshot};
		Value.Grid.OriginX = S.Real(); Value.Grid.OriginY = S.Real(); Value.Grid.CellSize = S.Real(); Value.Grid.HorizonRange = S.Real();
		Value.Grid.Width = static_cast<std::uint16_t>(S.Get(2)); Value.Grid.Height = static_cast<std::uint16_t>(S.Get(2));
		const auto Count = S.Get(4);
		if (!S.bValid || Count > Candidate.Samples.size()) { return ERuntimeStatus::InvalidConfiguration; }
		for (std::size_t Index = 0; Index < Count; ++Index)
		{
			Candidate.Samples[Index].Height = S.Real(); Candidate.Samples[Index].bHasHeight = S.Boolean();
		}
		Value.Samples = std::span{Candidate.Samples}.first(static_cast<std::size_t>(Count));
		if (!S.Done()) { return ERuntimeStatus::InvalidConfiguration; }
	}
	else if (!Snapshot.empty()) { return ERuntimeStatus::InvalidConfiguration; }
	if (!R.Done() || !Valid(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	if (Value.Kind == ESpatialCommand::QueueTerrain)
	{
		Scratch = Candidate;
		Value.Samples = std::span{Scratch.Samples}.first(Value.Samples.size());
	}
	Out = Value;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialReply(const FSpatialCommandReply& Reply, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Reply.Kind > ESpatialCommand::Release || Reply.Result.Status > ERuntimeStatus::UnknownSpatialDispatch
		|| Reply.Result.Spatial > Spatial::ESpatialStatus::Busy || Reply.Result.Provider > EProviderStatus::Empty
		|| Reply.Tile.CoverStatus > Spatial::ESpatialStatus::Busy || Reply.Tile.TerrainStatus > Spatial::ESpatialStatus::Busy
		|| Reply.Tile.LastProviderStatus > EProviderStatus::Empty || Reply.Chunk.size() > SpatialMaxChunkBytes
		|| Reply.Offset > Reply.TotalBytes || Reply.Chunk.size() > Reply.TotalBytes - Reply.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	const auto Required = ReplyHeaderBytes + Reply.Chunk.size();
	if (Bytes.size() < Required) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Bytes};
	W.Put(SpatialProtocolVersion, 2); W.Put(static_cast<std::uint8_t>(Reply.Kind), 1); W.Put(static_cast<std::uint8_t>(Reply.Result.Status), 1);
	W.Put(static_cast<std::uint8_t>(Reply.Result.Spatial), 1); W.Put(static_cast<std::uint8_t>(Reply.Result.Provider), 1); W.Put(Reply.Tick, 8);
	Tile(W, Reply.Tile); W.Peer(Reply.Pin.Source); W.Put(Reply.Pin.Generation, 8);
	W.Put(Reply.TotalBytes, 4); W.Put(Reply.Offset, 4); W.Put(Reply.Chunk.size(), 2);
	std::copy(Reply.Chunk.begin(), Reply.Chunk.end(), Bytes.begin() + W.Offset);
	OutWritten = Required;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialReply(std::span<const std::byte> Bytes, FSpatialCommandReply& Out) noexcept
{
	FReader R{Bytes};
	if (R.Get(2) != SpatialProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialCommandReply Value;
	Value.Kind = static_cast<ESpatialCommand>(R.Get(1)); Value.Result.Status = static_cast<ERuntimeStatus>(R.Get(1));
	Value.Result.Spatial = static_cast<Spatial::ESpatialStatus>(R.Get(1)); Value.Result.Provider = static_cast<EProviderStatus>(R.Get(1));
	Value.Tick = R.Get(8); Value.Tile = Tile(R); Value.Pin.Source = R.Peer(); Value.Pin.Generation = R.Get(8);
	Value.TotalBytes = static_cast<std::uint32_t>(R.Get(4)); Value.Offset = static_cast<std::uint32_t>(R.Get(4)); const auto Count = R.Get(2);
	if (!R.bValid || Count > Bytes.size() - R.Offset || Count > SpatialMaxChunkBytes || Value.Offset > Value.TotalBytes
		|| Count > Value.TotalBytes - Value.Offset || Value.Kind > ESpatialCommand::Release
		|| Value.Result.Status > ERuntimeStatus::UnknownSpatialDispatch || Value.Result.Spatial > Spatial::ESpatialStatus::Busy
		|| Value.Result.Provider > EProviderStatus::Empty) { return ERuntimeStatus::InvalidConfiguration; }
	Value.Chunk = Bytes.subspan(R.Offset, static_cast<std::size_t>(Count)); R.Offset += static_cast<std::size_t>(Count);
	if (!R.Done()) { return ERuntimeStatus::InvalidConfiguration; }
	Out = Value;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialFrame(const FSpatialServiceFrame& Frame, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Bytes.size() < SpatialFrameBytes) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Bytes};
	W.Put(Frame.Tick, 8);
	for (auto Value : {Frame.Tiles, Frame.CoverAdmissions, Frame.Projections, Frame.Rays, Frame.TerrainBuilds, Frame.CoverPublications,
		Frame.TerrainPublications, Frame.Credits, Frame.Tombstones, Frame.StaleResults, Frame.DispatchFailures}) { W.Put(Value, 4); }
	OutWritten = W.Offset;
	return ERuntimeStatus::Ready;
}
}
