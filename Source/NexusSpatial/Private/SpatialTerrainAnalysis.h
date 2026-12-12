#pragma once

#include "Spatial/SpatialTerrainCell.h"
#include "Spatial/SpatialTerrainGrid.h"
#include <span>

namespace Nexus::Spatial
{
class FSpatialTerrainAnalysis
{
public:
	FSpatialTerrainAnalysis(const FSpatialTerrainGrid& InGrid, std::span<FSpatialTerrainCell> InCells) noexcept;
	void Evaluate() noexcept;

private:
	[[nodiscard]] FSpatialTerrainCell* Find(int X, int Y) const noexcept;
	void MeasureSlope(FSpatialTerrainCell& Cell, int X, int Y) const noexcept;
	void MeasureHorizon(FSpatialTerrainCell& Cell, int X, int Y, std::size_t Direction) const noexcept;
	void MarkCrest(FSpatialTerrainCell& Cell, int X, int Y, std::size_t Direction) const noexcept;
	void MarkMilitaryCrest(const FSpatialTerrainCell& Crest, int X, int Y, std::size_t Direction) const noexcept;
	[[nodiscard]] static std::uint8_t Quantize(double SlopeSquared) noexcept;

	const FSpatialTerrainGrid& Grid;
	std::span<FSpatialTerrainCell> Cells;
};
}
