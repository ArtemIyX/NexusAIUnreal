#pragma once

#include "Geometry/FoliageSegment.h"
#include "Grid/FoliageCellCoord.h"
#include "March/FoliageDdaAxis.h"

namespace Nexus::Foliage
{
class FFoliageDda
{
public:
	FFoliageDda(const FFoliageSegment& Segment, double CellSize, std::int32_t TileStride) noexcept;
	[[nodiscard]] double Next() const noexcept;
	[[nodiscard]] const FFoliageCellCoord& GetCoord() const noexcept { return Coord; }
	void Advance(double Crossing) noexcept;

private:
	[[nodiscard]] FFoliageDdaAxis MakeAxis(double Start, double Delta, std::int32_t Index) const noexcept;
	void SetNext(FFoliageDdaAxis& Axis, std::int32_t Index) const noexcept;
	void AdvanceAxis(FFoliageDdaAxis& Axis, std::int32_t& Index, double Crossing) const noexcept;

	double CellSize;
	std::int32_t Stride;
	FFoliageCellCoord Coord;
	FFoliageDdaAxis X;
	FFoliageDdaAxis Y;
	FFoliageDdaAxis Z;
};
}
