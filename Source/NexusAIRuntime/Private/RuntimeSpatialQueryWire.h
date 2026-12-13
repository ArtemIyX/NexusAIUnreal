#pragma once

#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeSpatialWire.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "Spatial/SpatialOverwatchDefinitionCodec.h"

#include <algorithm>
#include <limits>

namespace Nexus::AIRuntime::QueryWire
{
inline constexpr std::uint32_t CommandMagic = 0x4351534E;
inline constexpr std::uint32_t ReplyMagic = 0x5251534E;
inline constexpr std::uint32_t ProviderMagic = 0x5051534E;
inline constexpr std::uint32_t ArtifactMagic = 0x4151534E;
inline constexpr std::uint16_t Version = 1;
struct FWriter
{
	std::span<std::byte> Bytes;
	std::size_t Offset = 0;
	bool bValid = true;
	void Put(std::uint64_t Value, std::size_t Count) noexcept
	{
		if (!Bytes.empty())
		{
			if (Offset > Bytes.size() || Count > Bytes.size() - Offset) { bValid = false; return; }
			for (std::size_t Index = 0; Index < Count; ++Index) { Bytes[Offset + Index] = static_cast<std::byte>(Value >> (8 * Index)); }
		}
		Offset += Count;
	}
	void Real(double Value) noexcept { bValid = bValid && std::isfinite(Value); Put(std::bit_cast<std::uint64_t>(Value), 8); }
	void Float(float Value) noexcept { bValid = bValid && std::isfinite(Value); Put(std::bit_cast<std::uint32_t>(Value), 4); }
	void Point(const Spatial::FSpatialPoint& Value) noexcept { Real(Value.X); Real(Value.Y); Real(Value.Z); }
	void Revision(const Spatial::FSpatialRevision& Value) noexcept { Put(Value.Key.World, 8); Put(Value.Key.Tile, 8); Put(Value.Tile, 8); Put(Value.Navigation, 8); Put(Value.Collision, 8); }
	void Key(FProviderWireKey Value) noexcept { Put(Value.Provider, 8); Put(Value.Incarnation, 8); Put(Value.Sequence, 8); }
	void Peer(FProviderPeerKey Value) noexcept { Put(Value.Source, 8); Put(Value.Generation, 8); Put(Value.Connection, 8); }
	void Raw(std::span<const std::byte> Value) noexcept { for (const auto Byte : Value) { Put(std::to_integer<std::uint8_t>(Byte), 1); } }
};
using FReader = SpatialWire::FReader;
inline float Float(FReader& R) noexcept { const auto Value = std::bit_cast<float>(static_cast<std::uint32_t>(R.Get(4))); if (!std::isfinite(Value)) { R.bValid = false; } return Value; }
inline void Exposure(FWriter& W, const FSpatialExposureKey& Value) noexcept { W.Put(Value.PublicationId, 8); W.Revision(Value.Source); }
inline FSpatialExposureKey Exposure(FReader& R) noexcept { const auto Id = R.Get(8); return {Id, R.Revision()}; }
inline bool ValidExposure(const FSpatialExposureKey& Value) noexcept { return Value.PublicationId == 0 ? Value.Source == Spatial::FSpatialRevision{} : Value.Source.IsValid(); }
inline void Location(FWriter& W, const Spatial::FSpatialNavLocation& Value) noexcept { W.Point(Value.Position); W.Put(Value.Polygon, 8); }
inline Spatial::FSpatialNavLocation Location(FReader& R) noexcept { const auto Point = R.Point(); return {Point, R.Get(8)}; }
inline void CoverKey(FWriter& W, Spatial::FSpatialCoverKey Value) noexcept { W.Put(Value.Edge, 8); W.Put(Value.Sample, 4); }
inline Spatial::FSpatialCoverKey CoverKey(FReader& R) noexcept { const auto Edge = R.Get(8); return {Edge, static_cast<std::uint32_t>(R.Get(4))}; }
inline void Profile(FWriter& W, const Spatial::FSpatialPathProfile& Value) noexcept
{
	W.bValid = W.bValid && Value.IsValid();
	for (const auto Factor : Value.AreaFactors) { W.Float(Factor); }
	W.Put(Value.ForbiddenAreas, 8); W.Float(Value.MinFactor); W.Float(Value.ExposureWeight);
}
inline Spatial::FSpatialPathProfile Profile(FReader& R) noexcept
{
	Spatial::FSpatialPathProfile Value;
	for (auto& Factor : Value.AreaFactors) { Factor = Float(R); }
	Value.ForbiddenAreas = R.Get(8); Value.MinFactor = Float(R); Value.ExposureWeight = Float(R);
	if (!Value.IsValid()) { R.bValid = false; }
	return Value;
}
inline void Stats(FWriter& W, const Spatial::FSpatialQueryStats& Value) noexcept
{
	for (const auto Count : {Value.Generated, Value.CheapQualified, Value.NavQualified, Value.NavSearches, Value.Projections,
		Value.RaysSubmitted, Value.RayPackets, Value.RayEvaluated, Value.RayRejected, Value.BoundPruned})
	{
		if (Count > UINT32_MAX) { W.bValid = false; } W.Put(Count, 4);
	}
}
inline Spatial::FSpatialQueryStats Stats(FReader& R) noexcept
{
	Spatial::FSpatialQueryStats Value;
	Value.Generated = R.Get(4); Value.CheapQualified = R.Get(4); Value.NavQualified = R.Get(4); Value.NavSearches = R.Get(4);
	Value.Projections = R.Get(4); Value.RaysSubmitted = R.Get(4); Value.RayPackets = R.Get(4);
	Value.RayEvaluated = R.Get(4); Value.RayRejected = R.Get(4); Value.BoundPruned = R.Get(4);
	return Value;
}
inline bool ValidHit(const Spatial::FSpatialRayHit& Hit) noexcept
{
	return SpatialWire::Finite(Hit.Position) && SpatialWire::Finite(Hit.Normal) && std::isfinite(Hit.Distance) && Hit.Distance >= 0;
}
inline void Hit(FWriter& W, const Spatial::FSpatialRayHit& Value) noexcept
{
	W.bValid = W.bValid && ValidHit(Value);
	W.Point(Value.Position); W.Point(Value.Normal); W.Real(Value.Distance); W.Put(Value.Obstacle, 8); W.Put(Value.Material, 8); W.Put(Value.bIsBlocking, 1);
}
inline Spatial::FSpatialRayHit Hit(FReader& R) noexcept
{
	Spatial::FSpatialRayHit Value;
	Value.Position = R.Point(); Value.Normal = R.Point(); Value.Distance = R.Real(); Value.Obstacle = R.Get(8); Value.Material = R.Get(8); Value.bIsBlocking = R.Boolean();
	if (!ValidHit(Value)) { R.bValid = false; }
	return Value;
}
inline bool ValidPath(const Spatial::FSpatialPathResult& Value) noexcept
{
	return std::isfinite(Value.Cost) && Value.Cost >= 0 && std::isfinite(Value.Distance) && Value.Distance >= 0
		&& std::isfinite(Value.IntegratedExposure) && Value.IntegratedExposure >= 0 && Value.IntegratedExposure <= Value.Distance
		&& Value.ExposureCoverage <= Spatial::ESpatialExposureCoverage::Incomplete;
}
inline Spatial::FSpatialQueryDefinition IgnoredDefinition() noexcept
{
	Spatial::FSpatialQueryDefinition Value; Value.Id = UINT64_MAX; return Value;
}
inline bool ValidRequest(const FSpatialRuntimeQueryRequest& Value) noexcept
{
	Spatial::FSpatialQueryDefinitionValue Definition;
	if (Value.Source > ESpatialQueryInputSource::NavigationFallback || !Value.Revision.IsValid()
		|| ((Value.Source == ESpatialQueryInputSource::Tile || Value.Overwatch) && (Value.Tile != Value.Revision.Key || Value.TileIncarnation == 0))
		|| (Value.Source == ESpatialQueryInputSource::NavigationFallback && !Value.Overwatch && !Value.Definition.bAllowsNavFallback)
		|| Value.Sequence == 0 || !SpatialWire::Finite(Value.Origin.Position) || (!Value.Overwatch && !SpatialWire::Finite(Value.Target))
		|| !std::isfinite(Value.OriginProjectionDistance) || Value.OriginProjectionDistance < 0 || Value.OriginProjectionDistance > 2
		|| (!Value.bProjectOrigin && Value.Origin.Polygon == 0) || !Value.Path.IsValid() || !ValidExposure(Value.Exposure)
		|| (Value.Exposure.PublicationId != 0 && Value.Exposure.Source != Value.Revision)
		|| Value.Excluded.size() > Spatial::FSpatialQueryLimits::MaxExcluded
		|| (!Value.Overwatch && Spatial::FSpatialQueryDefinitionCodec::Cook(Value.Definition, Definition) != Spatial::ESpatialStatus::Ready)) { return false; }
	for (const auto& Key : Value.Excluded) { if (Key.Edge == 0) { return false; } }
	if (Value.Overwatch)
	{
		Spatial::FSpatialOverwatchDefinitionValue Typed;
		if (Spatial::FSpatialOverwatchDefinitionCodec::Cook(Value.Overwatch->Definition, Typed) != Spatial::ESpatialStatus::Ready || Value.Overwatch->Samples.empty()
			|| Value.Overwatch->Samples.size() > Spatial::FSpatialOverwatchDefinition::MaxSamples) { return false; }
		double Sum = 0;
		for (const auto& Sample : Value.Overwatch->Samples)
		{
			if (!SpatialWire::Finite(Sample.Aim) || !std::isfinite(Sample.Weight) || Sample.Weight < 0) { return false; }
			Sum += Sample.Weight;
		}
		if (!std::isfinite(Sum) || Sum <= 0) { return false; }
	}
	return true;
}
}
