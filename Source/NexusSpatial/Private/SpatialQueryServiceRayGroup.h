#pragma once

#include "SpatialQueryServiceRayMember.h"
#include "Spatial/SpatialQueryServiceLimits.h"
#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialTicket.h"
#include <array>

namespace Nexus::Spatial
{
struct FSpatialQueryServiceRayGroup
{
	std::array<FSpatialQueryServiceRayMember, FSpatialQueryServiceLimits::MaxSlots> Members;
	FSpatialRevision Revision;
	FSpatialTicket Ticket;
	std::size_t MemberCount = 0;
	std::size_t RayCount = 0;
	bool bCancelIssued = false;
	bool bHasPollFailure = false;
};
}
