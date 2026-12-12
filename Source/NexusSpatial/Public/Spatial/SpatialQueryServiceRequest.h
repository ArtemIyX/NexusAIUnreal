#pragma once

#include "Spatial/SpatialQueryRequest.h"

namespace Nexus::Spatial
{
struct FSpatialQueryServiceRequest
{
	FSpatialQueryRequest Query;
	std::uint64_t Requester = 0;
	std::uint64_t Sequence = 0;
	std::uint8_t Priority = 0;
};
}
