#include "AIRuntime/RuntimeSpatialProtocol.h"
#include "RuntimeSpatialWire.h"
#include "Spatial/Providers/SpatialProviderCapabilities.h"

namespace Nexus::AIRuntime
{
using namespace SpatialWire;
ERuntimeStatus EncodeSpatialProviderRequest(const FSpatialProviderRequest& Request, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	const bool Projection = Request.Capability == Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection);
	const bool Rays = Request.Capability == Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays);
	if ((!Projection && !Rays) || !Request.Revision.IsValid() || Request.Key.Provider == 0 || Request.Key.Incarnation == 0
		|| Request.Key.Sequence == 0 || Request.ExpiryTick == 0 || Request.Schema != static_cast<std::uint32_t>(ESpatialWireSchema::ProviderRequest)
		|| (Projection && (!Request.Rays.empty() || !Finite(Request.Projection.Position)
			|| !std::isfinite(Request.Projection.MaxDistance) || Request.Projection.MaxDistance <= 0))
		|| (Rays && (Request.Rays.empty() || Request.Rays.size() > SpatialMaxRaysPerDispatch))) { return ERuntimeStatus::InvalidConfiguration; }
	for (const auto& Ray : Request.Rays)
	{
		if (!Finite(Ray.Start) || !Finite(Ray.End)
			|| (Ray.Start.X == Ray.End.X && Ray.Start.Y == Ray.End.Y && Ray.Start.Z == Ray.End.Z)) { return ERuntimeStatus::InvalidConfiguration; }
	}
	const std::size_t Required = ProviderHeaderBytes + (Projection ? 32 : 48 * Request.Rays.size());
	if (Bytes.size() < Required) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Bytes};
	W.Put(SpatialProtocolVersion, 2); W.Key(Request.Key); W.Put(Request.Capability, 8); W.Put(Request.Schema, 4);
	W.Put(Request.ExpiryTick, 8); W.Revision(Request.Revision); W.Put(Projection ? 0 : 1, 1); W.Put(Projection ? 1 : Request.Rays.size(), 2);
	if (Projection) { W.Point(Request.Projection.Position); W.Real(Request.Projection.MaxDistance); }
	else { for (const auto& Ray : Request.Rays) { W.Point(Ray.Start); W.Point(Ray.End); } }
	OutWritten = W.Offset;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus DecodeSpatialProviderRequest(std::span<const std::byte> Bytes, FSpatialProviderRequestScratch& Scratch, FSpatialProviderRequest& Out) noexcept
{
	FReader R{Bytes};
	if (R.Get(2) != SpatialProtocolVersion) { return ERuntimeStatus::InvalidConfiguration; }
	FSpatialProviderRequest Value;
	Value.Key = R.Key(); Value.Capability = R.Get(8); Value.Schema = static_cast<std::uint32_t>(R.Get(4));
	Value.ExpiryTick = R.Get(8); Value.Revision = R.Revision(); const auto Mode = R.Get(1), Count = R.Get(2);
	FSpatialProviderRequestScratch Candidate;
	if (Mode == 0 && Count == 1) { Value.Projection.Position = R.Point(); Value.Projection.MaxDistance = R.Real(); }
	else if (Mode == 1 && Count > 0 && Count <= Candidate.Rays.size())
	{
		for (std::size_t Index = 0; Index < Count; ++Index) { Candidate.Rays[Index].Start = R.Point(); Candidate.Rays[Index].End = R.Point(); }
		Value.Rays = std::span{Candidate.Rays}.first(static_cast<std::size_t>(Count));
	}
	else { return ERuntimeStatus::InvalidConfiguration; }
	if (!R.Done() || (Mode == 0 ? Value.Capability != Spatial::ToMask(Spatial::ESpatialProviderCapability::Projection)
		: Value.Capability != Spatial::ToMask(Spatial::ESpatialProviderCapability::SolidRays))) { return ERuntimeStatus::InvalidConfiguration; }
	std::array<std::byte, 4096> Validation;
	std::size_t Written = 0;
	if (EncodeSpatialProviderRequest(Value, Validation, Written) != ERuntimeStatus::Ready) { return ERuntimeStatus::InvalidConfiguration; }
	Scratch = Candidate;
	if (Mode == 1) { Value.Rays = std::span{Scratch.Rays}.first(static_cast<std::size_t>(Count)); }
	Out = Value;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialProjectionResult(const Spatial::FSpatialNavLocation& Location, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (!Finite(Location.Position) || Location.Polygon == 0) { return ERuntimeStatus::InvalidConfiguration; }
	if (Bytes.size() < 32) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Bytes}; W.Point(Location.Position); W.Put(Location.Polygon, 8); OutWritten = W.Offset;
	return ERuntimeStatus::Ready;
}
ERuntimeStatus EncodeSpatialRayResults(std::span<const Spatial::FSpatialRayHit> Hits, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept
{
	if (Hits.empty() || Hits.size() > SpatialMaxRaysPerDispatch) { return ERuntimeStatus::InvalidConfiguration; }
	for (const auto& Hit : Hits)
	{
		if (!Finite(Hit.Position) || !Finite(Hit.Normal) || !std::isfinite(Hit.Distance) || Hit.Distance < 0) { return ERuntimeStatus::InvalidConfiguration; }
	}
	if (Bytes.size() < 2 + 73 * Hits.size()) { return ERuntimeStatus::CapacityExceeded; }
	FWriter W{Bytes}; W.Put(Hits.size(), 2);
	for (const auto& Hit : Hits)
	{
		W.Point(Hit.Position); W.Point(Hit.Normal); W.Real(Hit.Distance); W.Put(Hit.Obstacle, 8); W.Put(Hit.Material, 8); W.Put(Hit.bIsBlocking, 1);
	}
	OutWritten = W.Offset;
	return ERuntimeStatus::Ready;
}
}
