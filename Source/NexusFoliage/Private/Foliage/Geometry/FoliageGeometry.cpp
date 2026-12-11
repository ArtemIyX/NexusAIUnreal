#include "Geometry/FoliageGeometry.h"
#include "Foliage/Data/Structs/FoliageGridLayout.h"
#include <cmath>
#include <limits>

namespace Nexus::Foliage
{
bool FFoliageGeometry::IsGridLayout(const FFoliageGridLayout& Layout) noexcept
{
	// Position bounds and this cell range keep every grid coordinate and neighbour in int32.
	constexpr double MinCellMetres = 0.125;
	constexpr double MaxCellMetres = 1024.0;
	constexpr std::uint32_t MaxTileSide = static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max());
	return Layout.CellSizeMetres >= MinCellMetres && Layout.CellSizeMetres <= MaxCellMetres
		&& Layout.TileSideCells > 0 && Layout.TileSideCells <= MaxTileSide;
}

bool FFoliageGeometry::IsPosition(const FFoliageVector& Value) noexcept
{
	return std::abs(Value.X) <= MaxPosition && std::abs(Value.Y) <= MaxPosition && std::abs(Value.Z) <= MaxPosition;
}

bool FFoliageGeometry::IsDensity(double Value) noexcept
{
	return Value >= 0.0 && Value <= MaxSigma;
}

bool FFoliageGeometry::IsPositiveVector(const FFoliageVector& Value, const double Min, const double Max) noexcept
{
	return Value.X >= Min && Value.X <= Max && Value.Y >= Min && Value.Y <= Max && Value.Z >= Min && Value.Z <= Max;
}

bool FFoliageGeometry::IsProfile(const FFoliageProfile& Value) noexcept
{
	return Value.Key != 0 && Value.SourceHash != 0 && Value.SamplingVersion != 0
		&& IsPositiveVector(Value.RadiiMetres, MinRadius, MaxRadius)
		&& IsDensity(Value.SigmaLow) && IsDensity(Value.SigmaHigh)
		&& std::abs(Value.SplitHeightMetres) <= Value.RadiiMetres.Z;
}

bool FFoliageGeometry::IsRotation(const FFoliageRotation& Value) noexcept
{
	const FFoliageVector Cross{Value.X.Y * Value.Y.Z - Value.X.Z * Value.Y.Y,
		Value.X.Z * Value.Y.X - Value.X.X * Value.Y.Z, Value.X.X * Value.Y.Y - Value.X.Y * Value.Y.X};
	return std::abs(Dot(Value.X, Value.X) - 1.0) <= RotationTolerance
		&& std::abs(Dot(Value.Y, Value.Y) - 1.0) <= RotationTolerance
		&& std::abs(Dot(Value.Z, Value.Z) - 1.0) <= RotationTolerance
		&& std::abs(Dot(Value.X, Value.Y)) <= RotationTolerance
		&& std::abs(Dot(Value.X, Value.Z)) <= RotationTolerance
		&& std::abs(Dot(Value.Y, Value.Z)) <= RotationTolerance
		&& Length(Subtract(Value.Z, Cross)) <= RotationTolerance;
}

bool FFoliageGeometry::IsPlacement(const FFoliagePlacement& Value) noexcept
{
	return Value.Key != 0 && Value.ProfileKey != 0 && IsPosition(Value.CentreMetres)
		&& IsPositiveVector(Value.Scale, MinScale, MaxScale) && IsRotation(Value.Rotation)
		&& IsDensity(Value.DensityMultiplier);
}

FFoliageVector FFoliageGeometry::Subtract(const FFoliageVector& A, const FFoliageVector& B) noexcept
{
	return {A.X - B.X, A.Y - B.Y, A.Z - B.Z};
}

double FFoliageGeometry::Dot(const FFoliageVector& A, const FFoliageVector& B) noexcept
{
	return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
}

double FFoliageGeometry::Length(const FFoliageVector& Value) noexcept
{
	return std::hypot(Value.X, Value.Y, Value.Z);
}

FFoliageVector FFoliageGeometry::Extent(const FFoliagePlacement& Placement, const FFoliageProfile& Profile) noexcept
{
	const FFoliageRotation& R = Placement.Rotation;
	const FFoliageVector& S = Placement.Scale;
	const FFoliageVector& D = Profile.RadiiMetres;
	// The transpose used at intersections is an exact inverse only for an exact rotation.
	// Inflate the bound to cover the accepted orthonormality tolerance.
	const double Padding = (S.X * D.X + S.Y * D.Y + S.Z * D.Z) * (8.0 * RotationTolerance);
	return {std::hypot(R.X.X * S.X * D.X, R.Y.X * S.Y * D.Y, R.Z.X * S.Z * D.Z) + Padding,
		std::hypot(R.X.Y * S.X * D.X, R.Y.Y * S.Y * D.Y, R.Z.Y * S.Z * D.Z) + Padding,
		std::hypot(R.X.Z * S.X * D.X, R.Y.Z * S.Y * D.Y, R.Z.Z * S.Z * D.Z) + Padding};
}

FFoliageVector FFoliageGeometry::ToLocal(const FFoliagePlacement& Placement, const FFoliageVector& Offset) noexcept
{
	return {Dot(Placement.Rotation.X, Offset) / Placement.Scale.X,
		Dot(Placement.Rotation.Y, Offset) / Placement.Scale.Y,
		Dot(Placement.Rotation.Z, Offset) / Placement.Scale.Z};
}

double FFoliageGeometry::SampleDensity(
	const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageVector& Point) noexcept
{
	const FFoliageVector Local = ToLocal(Placement, Subtract(Point, Placement.CentreMetres));
	const FFoliageVector Unit{Local.X / Profile.RadiiMetres.X, Local.Y / Profile.RadiiMetres.Y,
		Local.Z / Profile.RadiiMetres.Z};
	if (Dot(Unit, Unit) >= 1.0)
	{
		return 0.0;
	}
	return (Local.Z < Profile.SplitHeightMetres ? Profile.SigmaLow : Profile.SigmaHigh) * Placement.DensityMultiplier;
}
}
