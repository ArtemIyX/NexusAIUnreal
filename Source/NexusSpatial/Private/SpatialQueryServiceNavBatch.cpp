#include "SpatialQueryServiceNavBatch.h"

namespace Nexus::Spatial
{
bool FSpatialQueryServiceNavBatch::Equals(const FSpatialNavLocation& A, const FSpatialNavLocation& B) noexcept
{
	return A.Polygon == B.Polygon && A.Position == B.Position;
}

bool FSpatialQueryServiceNavBatch::Matches(const FSpatialRevision& InRevision,
	const FSpatialReachabilityRequest& InQuery) const noexcept
{
	return Revision == InRevision && Equals(Query.Origin, InQuery.Origin)
		&& Query.MaxCost == InQuery.MaxCost && Query.MaxSearchNodes == InQuery.MaxSearchNodes && Query.Path.Matches(InQuery.Path);
}

bool FSpatialQueryServiceNavBatch::Add(std::size_t Slot, std::span<const FSpatialNavLocation> Locations) noexcept
{
	const std::size_t OriginalCount = DestinationCount;
	FSpatialQueryServiceNavMember& Member = Members[MemberCount];
	Member.Count = 0;
	Member.Slot = Slot;
	for (const FSpatialNavLocation& Location : Locations)
	{
		std::size_t Index = 0;
		while (Index < DestinationCount && !Equals(Destinations[Index], Location))
		{
			++Index;
		}
		if (Index == Destinations.size())
		{
			DestinationCount = OriginalCount;
			return false;
		}
		if (Index == DestinationCount)
		{
			Destinations[DestinationCount++] = Location;
		}
		Member.Mapping[Member.Count++] = static_cast<std::uint16_t>(Index);
	}
	++MemberCount;
	return true;
}

FSpatialReachabilityRequest FSpatialQueryServiceNavBatch::GetQuery() const noexcept
{
	return {Query.Origin, std::span{Destinations}.first(DestinationCount), Query.MaxCost, Query.MaxSearchNodes, Query.Path};
}
}
