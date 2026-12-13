#pragma once

#include "Spatial/SpatialTerrainGrid.h"
#include "Spatial/SpatialTerrainLimits.h"
#include <cmath>

namespace Nexus::Spatial
{
[[nodiscard]] inline bool IsSpatialTerrainArtifactGridValid(const FSpatialTerrainGrid& Grid) noexcept
{
	using FLimits = FSpatialTerrainLimits;
	return Grid.Width != 0 && Grid.Height != 0
		&& std::isfinite(Grid.CellSize) && Grid.CellSize >= FLimits::MinCellSize && Grid.CellSize <= FLimits::MaxCellSize
		&& std::isfinite(Grid.HorizonRange) && Grid.HorizonRange >= Grid.CellSize
		&& Grid.HorizonRange <= FLimits::MaxHorizonMetres && Grid.HorizonRange <= Grid.CellSize * FLimits::MaxHorizonSteps
		&& std::isfinite(Grid.OriginX) && Grid.OriginX >= -FLimits::MaxCoordinate
		&& Grid.OriginX + Grid.Width * Grid.CellSize <= FLimits::MaxCoordinate
		&& std::isfinite(Grid.OriginY) && Grid.OriginY >= -FLimits::MaxCoordinate
		&& Grid.OriginY + Grid.Height * Grid.CellSize <= FLimits::MaxCoordinate;
}
}
