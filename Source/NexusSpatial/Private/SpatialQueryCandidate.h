#pragma once

#include "Spatial/SpatialQueryRow.h"

namespace Nexus::Spatial
{
struct FSpatialQueryCandidate
{
	FSpatialQueryRow Row;
	FSpatialPoint Normal;
	std::uint64_t Obstacle = 0;
	std::uint8_t Peeks = 0;
	std::size_t Diagnostic = static_cast<std::size_t>(-1);
	double Coverage = 0.0;
	double Protection = 0.0;
	double Proximity = 0.0;
	double Known = 0.0;
	double Upper = 0.0;
};
}
