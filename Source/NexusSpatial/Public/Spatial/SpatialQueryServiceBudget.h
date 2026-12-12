#pragma once

#include <cstddef>

namespace Nexus::Spatial
{
struct FSpatialQueryServiceBudget
{
	std::size_t Admissions = 0;
	std::size_t NavigationSearches = 0;
	std::size_t DispatchRays = 0;
};
}
