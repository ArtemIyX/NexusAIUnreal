#include "March/FoliageDda.h"
#include "Grid/FoliageGridIndex.h"
#include <algorithm>

namespace Nexus::Foliage
{
FFoliageDda::FFoliageDda(const FFoliageSegment& S, const double CellSize, const std::int32_t TileStride) noexcept
	: CellSize(CellSize), Stride(TileStride > 0 ? TileStride : 1),
	Coord(FFoliageGridIndex::GetCoord(S.From, CellSize, Stride)), X(MakeAxis(S.From.X, S.Delta.X, Coord.X)),
	Y(MakeAxis(S.From.Y, S.Delta.Y, Coord.Y)), Z(MakeAxis(S.From.Z, TileStride > 0 ? 0.0 : S.Delta.Z, Coord.Z))
{
}

FFoliageDdaAxis FFoliageDda::MakeAxis(const double Start, const double Delta, const std::int32_t Index) const noexcept
{
	const std::int32_t Step = (Delta > 0.0) - (Delta < 0.0);
	FFoliageDdaAxis Axis{Start, Delta, Step};
	SetNext(Axis, Index);
	return Axis;
}

void FFoliageDda::SetNext(FFoliageDdaAxis& Axis, const std::int32_t Index) const noexcept
{
	if (Axis.Step != 0)
	{
		// Half-open cells include their low face. A negative ray on that face advances before contributing.
		const std::int32_t Face = Index + (Axis.Step > 0 ? 1 : 0);
		Axis.Next = (FFoliageGridIndex::GetFace(Face, CellSize, Stride) - Axis.Start) / Axis.Delta;
	}
}

double FFoliageDda::Next() const noexcept
{
	return std::min({X.Next, Y.Next, Z.Next, 1.0});
}

void FFoliageDda::AdvanceAxis(FFoliageDdaAxis& Axis, std::int32_t& Index, const double Crossing) const noexcept
{
	if (Axis.Next <= Crossing)
	{
		Index += Axis.Step;
		SetNext(Axis, Index);
	}
}

void FFoliageDda::Advance(const double Crossing) noexcept
{
	AdvanceAxis(X, Coord.X, Crossing);
	AdvanceAxis(Y, Coord.Y, Crossing);
	AdvanceAxis(Z, Coord.Z, Crossing);
}
}
