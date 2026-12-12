#pragma once

#include "SpatialQueryServicePort.h"
#include "Spatial/SpatialQueryJob.h"

namespace Nexus::Spatial
{
struct FSpatialQueryServiceSlot
{
	FSpatialQueryServicePort Port;
	FSpatialQueryJob Job;
	FSpatialQueryResult Result;
	FSpatialRevision Revision;
	std::uint64_t Requester = 0;
	std::uint64_t Sequence = 0;
	std::uint32_t Generation = 0;
	std::uint8_t Priority = 0;
	ESpatialStatus Status = ESpatialStatus::Empty;
	bool bIsAdmitted = false;
	bool bIsCancelled = false;
	bool bIsStale = false;
	bool bNeedsOwnNavigation = false;
};
}
