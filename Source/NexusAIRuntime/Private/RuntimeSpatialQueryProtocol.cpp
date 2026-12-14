#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeSpatialQueryWire.h"

namespace Nexus::AIRuntime
{
namespace
{
void WriteQuery(QueryWire::FWriter& W, const FSpatialRuntimeQueryRequest& Value) noexcept
{
	W.Put(static_cast<std::uint8_t>(Value.Source), 1); W.Put(Value.Tile.World, 8); W.Put(Value.Tile.Tile, 8); W.Put(Value.TileIncarnation, 8);
	W.Revision(Value.Revision);
	Spatial::FSpatialQueryDefinitionValue Definition; W.bValid = Spatial::FSpatialQueryDefinitionCodec::Cook(Value.Overwatch ? QueryWire::IgnoredDefinition() : Value.Definition, Definition) == Spatial::ESpatialStatus::Ready;
	W.Raw(Definition.Bytes); QueryWire::Location(W, Value.Origin); W.Point(Value.Overwatch ? Spatial::FSpatialPoint{} : Value.Target); W.Put(Value.Overwatch ? 0 : Value.TargetObstacle, 8);
	W.Put(Value.Providers.Projection, 8); W.Put(Value.Providers.Navigation, 8); W.Put(Value.Providers.Rays, 8);
	QueryWire::Profile(W, Value.Path); QueryWire::Exposure(W, Value.Exposure); W.Put(Value.Sequence, 8); W.Put(Value.LifetimeTicks, 8); W.Put(Value.Priority, 1);
	W.Real(Value.OriginProjectionDistance); W.Put(Value.bProjectOrigin, 1); W.Put(Value.bCollectDiagnostics, 1);
	W.Put(Value.Excluded.size(), 2); for (const auto& Key : Value.Excluded) { QueryWire::CoverKey(W, Key); }
	W.Put(Value.Overwatch.has_value(), 1);
	if (Value.Overwatch)
	{
		Spatial::FSpatialOverwatchDefinitionValue Typed;
		W.bValid = W.bValid && Spatial::FSpatialOverwatchDefinitionCodec::Cook(Value.Overwatch->Definition, Typed) == Spatial::ESpatialStatus::Ready;
		W.Raw(Typed.Bytes); W.Put(Value.Overwatch->Samples.size(), 1);
		for (const auto& Sample : Value.Overwatch->Samples) { W.Point(Sample.Aim); W.Real(Sample.Weight); }
	}
}
bool ReadQuery(QueryWire::FReader& R, FSpatialQueryCommandScratch& Scratch, FSpatialRuntimeQueryRequest& Value) noexcept
{
	Value.Source = static_cast<ESpatialQueryInputSource>(R.Get(1)); Value.Tile.World = R.Get(8); Value.Tile.Tile = R.Get(8); Value.TileIncarnation = R.Get(8);
	Value.Revision = R.Revision();
	if (!R.bValid || R.Offset > R.Bytes.size() || Spatial::FSpatialQueryDefinitionCodec::EncodedBytes > R.Bytes.size() - R.Offset) { return false; }
	Spatial::FSpatialQueryDefinitionValue Definition;
	if (Spatial::FSpatialQueryDefinitionCodec::Decode(R.Bytes.subspan(R.Offset, Spatial::FSpatialQueryDefinitionCodec::EncodedBytes), Definition) != Spatial::ESpatialStatus::Ready) { return false; }
	R.Offset += Spatial::FSpatialQueryDefinitionCodec::EncodedBytes; Value.Definition = Definition.Definition;
	Value.Origin = QueryWire::Location(R); Value.Target = R.Point(); Value.TargetObstacle = R.Get(8);
	Value.Providers.Projection = R.Get(8); Value.Providers.Navigation = R.Get(8); Value.Providers.Rays = R.Get(8);
	Value.Path = QueryWire::Profile(R); Value.Exposure = QueryWire::Exposure(R); Value.Sequence = R.Get(8); Value.LifetimeTicks = R.Get(8); Value.Priority = static_cast<std::uint8_t>(R.Get(1));
	Value.OriginProjectionDistance = R.Real(); Value.bProjectOrigin = R.Boolean(); Value.bCollectDiagnostics = R.Boolean();
	const auto Count = R.Get(2);
	if (Count > Scratch.Excluded.size()) { return false; }
	for (std::size_t Index = 0; Index < Count; ++Index) { Scratch.Excluded[Index] = QueryWire::CoverKey(R); }
	Value.Excluded = std::span{Scratch.Excluded}.first(static_cast<std::size_t>(Count));
	if (R.Boolean())
	{
		if (!R.bValid || R.Offset > R.Bytes.size() || Spatial::FSpatialOverwatchDefinitionCodec::EncodedBytes > R.Bytes.size() - R.Offset) { return false; }
		Spatial::FSpatialOverwatchDefinitionValue Typed;
		if (Spatial::FSpatialOverwatchDefinitionCodec::Decode(R.Bytes.subspan(R.Offset, Spatial::FSpatialOverwatchDefinitionCodec::EncodedBytes), Typed) != Spatial::ESpatialStatus::Ready) { return false; }
		R.Offset += Spatial::FSpatialOverwatchDefinitionCodec::EncodedBytes;
		Spatial::FSpatialQueryDefinitionValue Placeholder;
		if (Spatial::FSpatialQueryDefinitionCodec::Cook(QueryWire::IgnoredDefinition(), Placeholder) != Spatial::ESpatialStatus::Ready || Placeholder.Bytes != Definition.Bytes
			|| std::bit_cast<std::uint64_t>(Value.Target.X) != 0 || std::bit_cast<std::uint64_t>(Value.Target.Y) != 0 || std::bit_cast<std::uint64_t>(Value.Target.Z) != 0 || Value.TargetObstacle != 0) { return false; }
		FSpatialRuntimeOverwatch Overwatch; Overwatch.Definition = Typed.Definition;
		const auto Samples = R.Get(1);
		if (Samples > Scratch.Samples.size()) { return false; }
		for (std::size_t Index = 0; Index < Samples; ++Index) { Scratch.Samples[Index].Aim = R.Point(); Scratch.Samples[Index].Weight = R.Real(); }
		Overwatch.Samples = std::span{Scratch.Samples}.first(static_cast<std::size_t>(Samples)); Value.Overwatch = Overwatch;
	}
	return R.Done() && QueryWire::ValidRequest(Value);
}
bool ValidCommand(const FSpatialQueryCommandView& Value) noexcept
{
	if (Value.Kind > ESpatialQueryCommand::ProviderAck || Value.Result.size() > SpatialQueryMaxResultBytes) { return false; }
	if (Value.Kind == ESpatialQueryCommand::Submit) { return QueryWire::ValidRequest(Value.Query) && Value.Result.empty(); }
	if (Value.Kind == ESpatialQueryCommand::ProviderResult || Value.Kind == ESpatialQueryCommand::ProviderAck)
	{
		return Value.ProviderKey.Provider != 0 && Value.ProviderKey.Incarnation != 0 && Value.ProviderKey.Sequence != 0
			&& Value.Capability != 0 && (Value.Capability & (Value.Capability - 1)) == 0 && Value.Revision.IsValid()
			&& Value.ProviderSchema == static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderResult)
			&& Value.Outcome <= EProviderStatus::Empty && (Value.Kind != ESpatialQueryCommand::ProviderAck || Value.Result.empty());
	}
	if (!Value.Result.empty()) { return false; }
	if (Value.Kind == ESpatialQueryCommand::ReadChunk || Value.Kind == ESpatialQueryCommand::ReleasePin)
	{
		return Value.Pin != 0 && (Value.Kind != ESpatialQueryCommand::ReadChunk || (Value.Length != 0 && Value.Length <= SpatialQueryMaxChunkBytes));
	}
	return Value.Incarnation != 0;
}
void Observation(QueryWire::FWriter& W, const FSpatialQueryObservation& Value) noexcept
{
	W.Put(Value.Incarnation, 8); W.Put(Value.Sequence, 8); W.Put(Value.DefinitionId, 8); W.Put(Value.DefinitionRevision, 8);
	W.Put(Value.AcceptedTick, 8); W.Put(Value.ExpiryTick, 8); W.Put(Value.Tick, 8); W.Revision(Value.Revision); W.Revision(Value.TerrainRevision);
	QueryWire::Exposure(W, Value.Exposure); W.Put(static_cast<std::uint8_t>(Value.Status), 1); QueryWire::Stats(W, Value.Stats);
}
FSpatialQueryObservation Observation(QueryWire::FReader& R) noexcept
{
	FSpatialQueryObservation Value;
	Value.Incarnation = R.Get(8); Value.Sequence = R.Get(8); Value.DefinitionId = R.Get(8); Value.DefinitionRevision = R.Get(8);
	Value.AcceptedTick = R.Get(8); Value.ExpiryTick = R.Get(8); Value.Tick = R.Get(8); Value.Revision = R.Revision(); Value.TerrainRevision = R.Revision();
	Value.Exposure = QueryWire::Exposure(R); Value.Status = static_cast<Spatial::ESpatialStatus>(R.Get(1)); Value.Stats = QueryWire::Stats(R);
	return Value;
}
void Reply(QueryWire::FWriter& W, const FSpatialQueryCommandReply& Value) noexcept
{
	W.Put(QueryWire::ReplyMagic, 4); W.Put(QueryWire::Version, 2); W.Put(static_cast<std::uint8_t>(Value.Kind), 1);
	W.Put(static_cast<std::uint16_t>(Value.Result.Status), 2); W.Put(static_cast<std::uint8_t>(Value.Result.Spatial), 1); W.Put(static_cast<std::uint8_t>(Value.Result.Provider), 1);
	W.Put(Value.Tick, 8); Observation(W, Value.Query); W.Peer(Value.Pin.Source); W.Put(Value.Pin.Generation, 8);
	W.Put(Value.TotalBytes, 4); W.Put(Value.Offset, 4); W.Put(Value.Chunk.size(), 2); W.Raw(Value.Chunk);
}
}
ERuntimeStatus EncodeSpatialQueryCommand(const FSpatialQueryCommandView& Command, std::span<std::byte> Payload,
	std::span<std::byte> Snapshot, FSpatialCommandSizes& Out) noexcept
{
	if (!ValidCommand(Command)) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FWriter Sizing{{}};
	if (Command.Kind == ESpatialQueryCommand::Submit) { WriteQuery(Sizing, Command.Query); }
	else { Sizing.Raw(Command.Result); }
	if (!Sizing.bValid || Sizing.Offset > SpatialQueryMaxResultBytes) { return ERuntimeStatus::InvalidConfiguration; }
	if (Payload.size() < SpatialQueryCommandHeaderBytes || Snapshot.size() < Sizing.Offset) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Payload};
	W.Put(QueryWire::CommandMagic, 4); W.Put(QueryWire::Version, 2); W.Put(static_cast<std::uint8_t>(Command.Kind), 1); W.Put(Command.Incarnation, 8);
	W.Put(Command.Pin, 8); W.Put(Command.Offset, 4); W.Put(Command.Length, 2); W.Key(Command.ProviderKey); W.Put(Command.Capability, 8);
	W.Put(static_cast<std::uint8_t>(Command.Outcome), 1); W.Revision(Command.Revision); W.Put(Command.ProviderSchema, 4); W.Put(Command.Result.size(), 2);
	QueryWire::FWriter S{Snapshot};
	if (Command.Kind == ESpatialQueryCommand::Submit) { WriteQuery(S, Command.Query); } else { S.Raw(Command.Result); }
	Out = {W.Offset, S.Offset}; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialQueryCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot,
	FSpatialQueryCommandScratch& Scratch, FSpatialQueryCommandView& Out) noexcept
{
	if (Payload.size() != SpatialQueryCommandHeaderBytes || Snapshot.size() > SpatialQueryMaxResultBytes) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FReader R{Payload};
	if (R.Get(4) != QueryWire::CommandMagic || R.Get(2) != QueryWire::Version) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryCommandView Value;
	Value.Kind = static_cast<ESpatialQueryCommand>(R.Get(1)); Value.Incarnation = R.Get(8); Value.Pin = R.Get(8);
	Value.Offset = static_cast<std::uint32_t>(R.Get(4)); Value.Length = static_cast<std::uint16_t>(R.Get(2)); Value.ProviderKey = R.Key(); Value.Capability = R.Get(8);
	Value.Outcome = static_cast<EProviderStatus>(R.Get(1)); Value.Revision = R.Revision(); Value.ProviderSchema = static_cast<std::uint32_t>(R.Get(4));
	const auto ResultBytes = R.Get(2);
	if (!R.Done()) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryCommandScratch Candidate;
	if (Value.Kind == ESpatialQueryCommand::Submit)
	{
		QueryWire::FReader Input{Snapshot}; if (ResultBytes != 0 || !ReadQuery(Input, Candidate, Value.Query)) { return ERuntimeStatus::InvalidConfiguration; }
	}
	else
	{
		if (ResultBytes != Snapshot.size()) { return ERuntimeStatus::InvalidConfiguration; } Value.Result = Snapshot;
	}
	if (!ValidCommand(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	Scratch = Candidate;
	if (Value.Kind == ESpatialQueryCommand::Submit)
	{
		Value.Query.Excluded = std::span{Scratch.Excluded}.first(Value.Query.Excluded.size());
		if (Value.Query.Overwatch) { Value.Query.Overwatch->Samples = std::span{Scratch.Samples}.first(Value.Query.Overwatch->Samples.size()); }
	}
	Out = Value; return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialQueryReply(const FSpatialQueryCommandReply& Value, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Value.Kind > ESpatialQueryCommand::ProviderAck || Value.Result.Status > ERuntimeStatus::StaleSpatialQuery || Value.Result.Provider > EProviderStatus::Empty
		|| Value.Result.Spatial > Spatial::ESpatialStatus::Expired || Value.Query.Status > Spatial::ESpatialStatus::Expired
		|| Value.Chunk.size() > SpatialQueryMaxChunkBytes || Value.Offset > Value.TotalBytes || Value.Chunk.size() > Value.TotalBytes - Value.Offset
		|| !QueryWire::ValidExposure(Value.Query.Exposure)) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FWriter Sizing{{}}; Reply(Sizing, Value);
	if (!Sizing.bValid) { return ERuntimeStatus::InvalidConfiguration; }
	if (Bytes.size() < Sizing.Offset) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Bytes}; Reply(W, Value); OutWritten = W.Offset; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialQueryReply(std::span<const std::byte> Bytes, FSpatialQueryCommandReply& Out) noexcept
{
	if (Bytes.size() < SpatialQueryReplyHeaderBytes || Bytes.size() > 4096) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FReader R{Bytes};
	if (R.Get(4) != QueryWire::ReplyMagic || R.Get(2) != QueryWire::Version) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialQueryCommandReply Value; Value.Kind = static_cast<ESpatialQueryCommand>(R.Get(1));
	const auto Status = R.Get(2); if (Status > static_cast<std::uint8_t>(ERuntimeStatus::StaleSpatialQuery)) { return ERuntimeStatus::InvalidConfiguration; }
	Value.Result.Status = static_cast<ERuntimeStatus>(Status); Value.Result.Spatial = static_cast<Spatial::ESpatialStatus>(R.Get(1)); Value.Result.Provider = static_cast<EProviderStatus>(R.Get(1));
	Value.Tick = R.Get(8); Value.Query = Observation(R); Value.Pin.Source = R.Peer(); Value.Pin.Generation = R.Get(8);
	Value.TotalBytes = static_cast<std::uint32_t>(R.Get(4)); Value.Offset = static_cast<std::uint32_t>(R.Get(4)); const auto Count = R.Get(2);
	if (!R.bValid || R.Offset > Bytes.size() || Count != Bytes.size() - R.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	Value.Chunk = Bytes.subspan(R.Offset); std::size_t Written = 0;
	std::array<std::byte, 4096> Validation;
	if (EncodeSpatialQueryReply(Value, Validation, Written) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	Out = Value; return ERuntimeStatus::Ready;
}
}
