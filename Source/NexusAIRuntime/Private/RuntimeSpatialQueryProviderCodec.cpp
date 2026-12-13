#include "AIRuntime/RuntimeSpatialQueryProtocol.h"
#include "RuntimeSpatialQueryWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"
#include "Spatial/Providers/SpatialExposureCodec.h"

namespace Nexus::AIRuntime
{
namespace
{
constexpr auto WireProjectionCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection);
constexpr auto WireNavigationCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::Reachability);
constexpr auto WireRayCapability = Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays);
bool ValidLarge(const FSpatialLargeProviderRequest& Value) noexcept
{
	if (Value.Kind > ESpatialProviderWork::QueryRays || Value.Schema != static_cast<std::uint32_t>(ESpatialQueryWireSchema::ProviderRequest)
		|| Value.Key.Provider == 0 || Value.Key.Incarnation == 0 || Value.Key.Sequence == 0 || !Value.Revision.IsValid()
		|| Value.ExpiryTick == 0 || !QueryWire::ValidExposure(Value.Exposure) || !Value.Path.IsValid()
		|| Value.Destinations.size() > SpatialQueryMaxDestinations || Value.Rays.size() > SpatialQueryMaxDispatchRays
		|| Value.ExposureBytes.size() > 20558) { return false; }
	const bool Nav = Value.Kind == ESpatialProviderWork::QueryNavigation;
	const bool Rays = Value.Kind == ESpatialProviderWork::CoverRays || Value.Kind == ESpatialProviderWork::QueryRays;
	if (Nav)
	{
		if (Value.Capability != WireNavigationCapability || Value.Origin.Polygon == 0 || !SpatialWire::Finite(Value.Origin.Position)
			|| Value.Destinations.empty() || !Value.Rays.empty() || !std::isfinite(Value.MaxCost) || Value.MaxCost < 0
			|| Value.MaxSearchNodes == 0 || Value.MaxSearchNodes > Spatial::FSpatialLimits::MaxSearchNodes) { return false; }
		for (const auto& Goal : Value.Destinations) { if (Goal.Polygon == 0 || !SpatialWire::Finite(Goal.Position)) { return false; } }
		if (Value.Exposure.PublicationId == 0 ? !Value.ExposureBytes.empty()
			: (Value.Exposure.Source != Value.Revision || Value.ExposureBytes.empty()
				|| Spatial::FSpatialExposureCodec::Validate(Value.ExposureBytes) != Spatial::ESpatialStatus::Ready)) { return false; }
		if (Value.Exposure.PublicationId != 0)
		{
			QueryWire::FReader ExposureReader{Value.ExposureBytes}; static_cast<void>(ExposureReader.Get(4)); static_cast<void>(ExposureReader.Get(2));
			if (ExposureReader.Revision() != Value.Revision) { return false; }
		}
	}
	else
	{
		if (!Value.Destinations.empty() || !Value.ExposureBytes.empty() || Value.Exposure.PublicationId != 0) { return false; }
		if (Rays)
		{
			if (Value.Capability != WireRayCapability || Value.Rays.empty()) { return false; }
			for (const auto& Ray : Value.Rays)
			{
				if (!SpatialWire::Finite(Ray.Start) || !SpatialWire::Finite(Ray.End)
					|| (Ray.Start.X == Ray.End.X && Ray.Start.Y == Ray.End.Y && Ray.Start.Z == Ray.End.Z)) { return false; }
			}
		}
		else if (Value.Capability != WireProjectionCapability || !Value.Rays.empty() || !SpatialWire::Finite(Value.Origin.Position)
			|| !std::isfinite(Value.ProjectionDistance) || Value.ProjectionDistance < 0
			|| (Value.Kind == ESpatialProviderWork::CoverProjection ? Value.ProjectionDistance == 0 : Value.ProjectionDistance > 2)) { return false; }
	}
	return true;
}
void WriteLarge(QueryWire::FWriter& W, const FSpatialLargeProviderRequest& Value) noexcept
{
	W.Put(QueryWire::ProviderMagic, 4); W.Put(QueryWire::Version, 2); W.Put(static_cast<std::uint8_t>(Value.Kind), 1); W.Key(Value.Key);
	W.Put(Value.Capability, 8); W.Put(Value.Schema, 4); W.Put(Value.ExpiryTick, 8); W.Revision(Value.Revision); QueryWire::Exposure(W, Value.Exposure);
	QueryWire::Location(W, Value.Origin); W.Real(Value.ProjectionDistance); W.Real(Value.MaxCost); W.Put(Value.MaxSearchNodes, 4);
	W.Put(Value.Destinations.size(), 2); W.Put(Value.Rays.size(), 2); W.Put(Value.ExposureBytes.size(), 2); QueryWire::Profile(W, Value.Path);
	for (const auto& Goal : Value.Destinations) { QueryWire::Location(W, Goal); }
	for (const auto& Ray : Value.Rays) { W.Point(Ray.Start); W.Point(Ray.End); }
	W.Raw(Value.ExposureBytes);
}
}
ERuntimeStatus EncodeSpatialLargeProviderRequest(const FSpatialLargeProviderRequest& Value, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (!ValidLarge(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FWriter Sizing{{}}; WriteLarge(Sizing, Value);
	if (!Sizing.bValid || Sizing.Offset > SpatialQueryMaxRequestBytes) { return ERuntimeStatus::InvalidConfiguration; }
	if (Bytes.size() < Sizing.Offset) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Bytes}; WriteLarge(W, Value); OutWritten = W.Offset; return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialLargeProviderRequest(std::span<const std::byte> Bytes, FSpatialLargeProviderScratch& Scratch, FSpatialLargeProviderRequest& Out) noexcept
{
	if (Bytes.size() < SpatialQueryProviderHeaderBytes || Bytes.size() > SpatialQueryMaxRequestBytes) { return ERuntimeStatus::InvalidConfiguration; }
	QueryWire::FReader R{Bytes};
	if (R.Get(4) != QueryWire::ProviderMagic || R.Get(2) != QueryWire::Version) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialLargeProviderRequest Value; Value.Kind = static_cast<ESpatialProviderWork>(R.Get(1)); Value.Key = R.Key();
	Value.Capability = R.Get(8); Value.Schema = static_cast<std::uint32_t>(R.Get(4)); Value.ExpiryTick = R.Get(8); Value.Revision = R.Revision(); Value.Exposure = QueryWire::Exposure(R);
	Value.Origin = QueryWire::Location(R); Value.ProjectionDistance = R.Real(); Value.MaxCost = R.Real(); Value.MaxSearchNodes = static_cast<std::uint32_t>(R.Get(4));
	const auto Goals = R.Get(2), Rays = R.Get(2), ExposureBytes = R.Get(2); Value.Path = QueryWire::Profile(R);
	if (!R.bValid || Goals > SpatialQueryMaxDestinations || Rays > SpatialQueryMaxDispatchRays
		|| Goals * 32 + Rays * 48 + ExposureBytes != Bytes.size() - R.Offset) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialLargeProviderScratch Candidate;
	for (std::size_t Index = 0; Index < Goals; ++Index) { Candidate.Destinations[Index] = QueryWire::Location(R); }
	for (std::size_t Index = 0; Index < Rays; ++Index) { Candidate.Rays[Index].Start = R.Point(); Candidate.Rays[Index].End = R.Point(); }
	Value.Destinations = std::span{Candidate.Destinations}.first(static_cast<std::size_t>(Goals)); Value.Rays = std::span{Candidate.Rays}.first(static_cast<std::size_t>(Rays));
	Value.ExposureBytes = Bytes.subspan(R.Offset, static_cast<std::size_t>(ExposureBytes)); R.Offset += static_cast<std::size_t>(ExposureBytes);
	if (!R.Done() || !ValidLarge(Value)) { return ERuntimeStatus::InvalidConfiguration; }
	Scratch = Candidate; Value.Destinations = std::span{Scratch.Destinations}.first(static_cast<std::size_t>(Goals)); Value.Rays = std::span{Scratch.Rays}.first(static_cast<std::size_t>(Rays));
	Out = Value; return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialNavigationResults(std::span<const Spatial::FSpatialPathResult> Results, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Results.empty() || Results.size() > SpatialQueryMaxDestinations) { return ERuntimeStatus::InvalidConfiguration; }
	for (const auto& Result : Results) { if (!QueryWire::ValidPath(Result)) { return ERuntimeStatus::InvalidConfiguration; } }
	const auto Required = 2 + Results.size() * 26;
	if (Bytes.size() < Required) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Bytes}; W.Put(Results.size(), 2);
	for (const auto& Result : Results)
	{
		W.Put(Result.bIsReachable, 1); W.Real(Result.Cost); W.Real(Result.Distance); W.Real(Result.IntegratedExposure); W.Put(static_cast<std::uint8_t>(Result.ExposureCoverage), 1);
	}
	OutWritten = W.Offset; return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialQueryRayResults(std::span<const Spatial::FSpatialRayHit> Results, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Results.empty() || Results.size() > SpatialQueryMaxDispatchRays) { return ERuntimeStatus::InvalidConfiguration; }
	for (const auto& Result : Results) { if (!QueryWire::ValidHit(Result)) { return ERuntimeStatus::InvalidConfiguration; } }
	if (Bytes.size() < 2 + Results.size() * 73) { return ERuntimeStatus::CapacityExceeded; }
	QueryWire::FWriter W{Bytes}; W.Put(Results.size(), 2); for (const auto& Result : Results) { Hit(W, Result); }
	OutWritten = W.Offset; return ERuntimeStatus::Ready;
}
}
