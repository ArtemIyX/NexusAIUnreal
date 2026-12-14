#pragma once

#include "AIRuntime/RuntimeSpatialProtocol.h"

#include <bit>
#include <cmath>

namespace Nexus::AIRuntime::SpatialWire
{
inline constexpr std::size_t CommandHeaderBytes = 145;
inline constexpr std::size_t ReplyHeaderBytes = 230;
inline constexpr std::size_t ProviderHeaderBytes = 89;
struct FWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	void Put(std::uint64_t Value, std::size_t Count) noexcept
	{
		for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset++] = static_cast<std::byte>(Value >> (8 * Index)); }
	}
	void Real(double Value) noexcept { Put(std::bit_cast<std::uint64_t>(Value), 8); }
	void Point(const Spatial::FSpatialPoint& Value) noexcept { Real(Value.X); Real(Value.Y); Real(Value.Z); }
	void Revision(const Spatial::FSpatialRevision& Value) noexcept
	{
		Put(Value.Key.World, 8); Put(Value.Key.Tile, 8); Put(Value.Tile, 8); Put(Value.Navigation, 8); Put(Value.Collision, 8);
	}
	void Key(FProviderWireKey Value) noexcept { Put(Value.Provider, 8); Put(Value.Incarnation, 8); Put(Value.Sequence, 8); }
	void Peer(FProviderPeerKey Value) noexcept { Put(Value.Source, 8); Put(Value.Generation, 8); Put(Value.Connection, 8); }
};
struct FReader
{
	std::span<const std::byte> Bytes;
	std::size_t Offset = 0;
	bool bValid = true;
	std::uint64_t Get(std::size_t Count) noexcept
	{
		if (Offset > Bytes.size() || Count > Bytes.size() - Offset) { bValid = false; return 0; }
		std::uint64_t Value = 0;
		for (std::size_t Index = 0; Index < Count; ++Index) { Value |= std::uint64_t(std::to_integer<std::uint8_t>(Bytes[Offset++])) << (8 * Index); }
		return Value;
	}
	bool Boolean() noexcept { const auto Value = Get(1); if (Value > 1) { bValid = false; } return Value != 0; }
	double Real() noexcept { const auto Value = std::bit_cast<double>(Get(8)); if (!std::isfinite(Value)) { bValid = false; } return Value; }
	Spatial::FSpatialPoint Point() noexcept { const double X = Real(), Y = Real(), Z = Real(); return {X, Y, Z}; }
	Spatial::FSpatialRevision Revision() noexcept
	{
		Spatial::FSpatialRevision Value;
		Value.Key.World = Get(8); Value.Key.Tile = Get(8); Value.Tile = Get(8); Value.Navigation = Get(8); Value.Collision = Get(8);
		return Value;
	}
	FProviderWireKey Key() noexcept { FProviderWireKey Value; Value.Provider = Get(8); Value.Incarnation = Get(8); Value.Sequence = Get(8); return Value; }
	FProviderPeerKey Peer() noexcept { FProviderPeerKey Value; Value.Source = Get(8); Value.Generation = Get(8); Value.Connection = Get(8); return Value; }
	bool Done() const noexcept { return bValid && Offset == Bytes.size(); }
};
inline bool Finite(const Spatial::FSpatialPoint& Value) noexcept
{
	return std::isfinite(Value.X) && std::isfinite(Value.Y) && std::isfinite(Value.Z);
}
inline bool Valid(const FSpatialCommandView& Value) noexcept
{
	if (Value.Kind > ESpatialCommand::Release || Value.Publication > ESpatialPublication::Terrain
		|| Value.Outcome > EProviderStatus::Empty) { return false; }
	if (Value.Kind == ESpatialCommand::ProviderResult || Value.Kind == ESpatialCommand::ProviderAck)
	{
		return Value.ProviderKey.Provider != 0 && Value.ProviderKey.Incarnation != 0 && Value.ProviderKey.Sequence != 0
			&& Value.Capability != 0 && (Value.Capability & (Value.Capability - 1)) == 0
			&& Value.ProviderSchema != 0 && Value.Revision.IsValid()
			&& (Value.Kind != ESpatialCommand::ProviderAck || Value.Result.empty());
	}
	if (Value.Kind == ESpatialCommand::ActivateProvider) { return Value.Provider != 0; }
	if (Value.Kind == ESpatialCommand::ReadChunk || Value.Kind == ESpatialCommand::Release)
	{
		return Value.Pin != 0 && (Value.Kind != ESpatialCommand::ReadChunk || (Value.Length != 0 && Value.Length <= SpatialMaxChunkBytes));
	}
	if (!Value.Tile.IsValid() || (Value.Kind == ESpatialCommand::Register ? Value.Incarnation != 0 : Value.Incarnation == 0)) { return false; }
	if (Value.Kind == ESpatialCommand::Register || Value.Kind == ESpatialCommand::RequestRevision || Value.Kind == ESpatialCommand::QueueTerrain || Value.Kind == ESpatialCommand::Pin)
	{
		if (!Value.Revision.IsValid() || Value.Revision.Key != Value.Tile) { return false; }
	}
	if (Value.Kind == ESpatialCommand::QueueTerrain)
	{
		const auto Cells = std::uint64_t(Value.Grid.Width) * Value.Grid.Height;
		if (Cells == 0 || Cells > 4096 || Cells != Value.Samples.size()
			|| !std::isfinite(Value.Grid.OriginX) || !std::isfinite(Value.Grid.OriginY)
			|| !std::isfinite(Value.Grid.CellSize) || Value.Grid.CellSize <= 0
			|| !std::isfinite(Value.Grid.HorizonRange) || Value.Grid.HorizonRange < 0) { return false; }
		for (const auto& Sample : Value.Samples) { if (Sample.bHasHeight && !std::isfinite(Sample.Height)) { return false; } }
	}
	return true;
}
inline void Tile(FWriter& Writer, const FSpatialTileObservation& Tile) noexcept
{
	Writer.Put(Tile.Key.World, 8); Writer.Put(Tile.Key.Tile, 8); Writer.Put(Tile.Incarnation, 8);
	Writer.Revision(Tile.Requested); Writer.Revision(Tile.CoverRevision); Writer.Revision(Tile.TerrainRevision);
	Writer.Put(Tile.Providers.ProjectionProvider, 8); Writer.Put(Tile.Providers.SolidRayProvider, 8);
	Writer.Put(static_cast<std::uint8_t>(Tile.CoverStatus), 1); Writer.Put(static_cast<std::uint8_t>(Tile.TerrainStatus), 1);
	Writer.Put(static_cast<std::uint8_t>(Tile.LastProviderStatus), 1); Writer.Put(Tile.Tick, 8);
	Writer.Put(Tile.bCoverQueued, 1); Writer.Put(Tile.bCoverBusy, 1); Writer.Put(Tile.bTerrainQueued, 1);
}
inline FSpatialTileObservation Tile(FReader& Reader) noexcept
{
	FSpatialTileObservation Tile;
	Tile.Key.World = Reader.Get(8); Tile.Key.Tile = Reader.Get(8); Tile.Incarnation = Reader.Get(8);
	Tile.Requested = Reader.Revision(); Tile.CoverRevision = Reader.Revision(); Tile.TerrainRevision = Reader.Revision();
	Tile.Providers.ProjectionProvider = Reader.Get(8); Tile.Providers.SolidRayProvider = Reader.Get(8);
	Tile.CoverStatus = static_cast<Spatial::ESpatialStatus>(Reader.Get(1)); Tile.TerrainStatus = static_cast<Spatial::ESpatialStatus>(Reader.Get(1));
	Tile.LastProviderStatus = static_cast<EProviderStatus>(Reader.Get(1)); Tile.Tick = Reader.Get(8);
	Tile.bCoverQueued = Reader.Boolean(); Tile.bCoverBusy = Reader.Boolean(); Tile.bTerrainQueued = Reader.Boolean();
	if (Tile.CoverStatus > Spatial::ESpatialStatus::Busy || Tile.TerrainStatus > Spatial::ESpatialStatus::Busy || Tile.LastProviderStatus > EProviderStatus::Empty) { Reader.bValid = false; }
	return Tile;
}
}
