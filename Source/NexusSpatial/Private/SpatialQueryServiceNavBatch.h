#pragma once

#include "SpatialQueryServiceNavMember.h"
#include "Spatial/SpatialQueryServiceLimits.h"
#include "Spatial/SpatialReachabilityRequest.h"
#include "Spatial/SpatialRevision.h"

namespace Nexus::Spatial
{
class FSpatialQueryServiceNavBatch
{
public:
	FSpatialQueryServiceNavBatch(const FSpatialRevision& InRevision, const FSpatialReachabilityRequest& InQuery) noexcept
		: Revision(InRevision), Query(InQuery) {}

	[[nodiscard]] bool Matches(const FSpatialRevision& InRevision, const FSpatialReachabilityRequest& InQuery) const noexcept;
	[[nodiscard]] bool Add(std::size_t Slot, std::span<const FSpatialNavLocation> Locations) noexcept;
	[[nodiscard]] FSpatialReachabilityRequest GetQuery() const noexcept;
	[[nodiscard]] std::span<const FSpatialQueryServiceNavMember> GetMembers() const noexcept
	{
		return std::span{Members}.first(MemberCount);
	}

private:
	[[nodiscard]] static bool Equals(const FSpatialNavLocation& A, const FSpatialNavLocation& B) noexcept;

	FSpatialRevision Revision;
	FSpatialReachabilityRequest Query;
	std::array<FSpatialNavLocation, FSpatialLimits::MaxDestinations> Destinations;
	std::array<FSpatialQueryServiceNavMember, FSpatialQueryServiceLimits::MaxSlots> Members;
	std::size_t DestinationCount = 0;
	std::size_t MemberCount = 0;
};
}
