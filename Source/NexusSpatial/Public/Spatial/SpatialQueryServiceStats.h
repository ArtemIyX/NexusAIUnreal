#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryServiceStats
{
	std::size_t Admissions = 0;
	std::size_t NavigationSearches = 0;
	std::size_t NavigationDestinations = 0;
	std::size_t NavigationMembers = 0;
	std::size_t NavigationDeferred = 0;
	std::size_t RaysDispatched = 0;
	std::size_t PhysicsBatches = 0;
	std::size_t PhysicsMembers = 0;
	std::size_t PhysicsDrained = 0;
};
}
