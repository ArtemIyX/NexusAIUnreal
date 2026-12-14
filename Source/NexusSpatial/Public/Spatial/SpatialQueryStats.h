#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryStats
{
	std::size_t Generated = 0;
	std::size_t CheapQualified = 0;
	std::size_t NavQualified = 0;
	std::size_t NavSearches = 0;
	std::size_t Projections = 0;
	std::size_t RaysSubmitted = 0;
	std::size_t RayPackets = 0;
	std::size_t RayEvaluated = 0;
	std::size_t RayRejected = 0;
	std::size_t BoundPruned = 0;
};
}
