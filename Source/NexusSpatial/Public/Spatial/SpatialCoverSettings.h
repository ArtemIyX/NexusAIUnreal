#pragma once

#include "Spatial/SpatialCoverMaterial.h"
#include <span>

namespace Nexus::Spatial
{
struct FSpatialCoverSettings
{
	double Spacing = 0.75;
	double StandOff = 0.35;
	double MergeDistance = 0.35;
	double CellSize = 2.0;
	std::span<const FSpatialCoverMaterial> Materials;
};
}
