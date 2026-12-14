#include "AIRuntime/SpatialClientArtifact.h"

namespace Nexus::AIRuntime
{
FSpatialClientArtifact::FSpatialClientArtifact(FConstructionToken) noexcept {}
bool FSpatialClientArtifact::GetQueryView(FSpatialQueryArtifactView& Out) const noexcept
{
	if (!bSealed || Kind != ESpatialClientArtifact::Query)
	{
		return false;
	}
	Out = QueryView;
	return true;
}
bool FSpatialClientArtifact::GetCoverView(Spatial::FSpatialCoverArtifactView& Out) const noexcept
{
	if (!bSealed || Kind != ESpatialClientArtifact::Cover)
	{
		return false;
	}
	Out = CoverView;
	return true;
}
bool FSpatialClientArtifact::GetTerrainView(Spatial::FSpatialTerrainArtifactView& Out) const noexcept
{
	if (!bSealed || Kind != ESpatialClientArtifact::Terrain)
	{
		return false;
	}
	Out = TerrainView;
	return true;
}
bool FSpatialClientArtifact::Seal(ESpatialClientArtifact InKind, std::size_t Count) noexcept
{
	if (Count > Bytes.size())
	{
		return false;
	}
	const auto Body = std::span<const std::byte>{Bytes}.first(Count);
	bool bValid = false;
	if (InKind == ESpatialClientArtifact::Query)
	{
		bValid = DecodeSpatialQueryArtifact(Body, QueryData, QueryView) == ERuntimeStatus::Ready;
	}
	else if (InKind == ESpatialClientArtifact::Cover)
	{
		bValid = Spatial::FSpatialCoverArtifactCodec::DecodeInto(Body, CoverData, CoverView) == Spatial::ESpatialStatus::Ready;
	}
	else
	{
		bValid = Spatial::FSpatialTerrainArtifactCodec::DecodeInto(Body, TerrainData, TerrainView) == Spatial::ESpatialStatus::Ready;
	}
	if (!bValid)
	{
		return false;
	}
	Kind = InKind;
	ByteCount = Count;
	bSealed = true;
	return true;
}
} // namespace Nexus::AIRuntime
