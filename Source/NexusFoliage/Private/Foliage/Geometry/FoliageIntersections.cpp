#include "Geometry/FoliageIntersections.h"
#include "Foliage/Data/Structs/FoliageMedium.h"
#include "Geometry/FoliageChordDirection.h"
#include "Geometry/FoliageFusedMath.h"
#include "Geometry/FoliageGeometry.h"
#include "Geometry/FoliageRayChord.h"
#include "Profiling/FoliageInsights.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Foliage
{
FFoliageChordDirection FFoliageIntersections::PrepareDirection(
	const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageVector& Delta) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_NormalizeEllipsoid);
	const FFoliageRotation& Rotation = Placement.Rotation;
	const FFoliageVector& Scale = Placement.Scale;
	const bool bIsIdentity = Rotation.X.X == 1.0 && Rotation.X.Y == 0.0 && Rotation.X.Z == 0.0
		&& Rotation.Y.X == 0.0 && Rotation.Y.Y == 1.0 && Rotation.Y.Z == 0.0
		&& Rotation.Z.X == 0.0 && Rotation.Z.Y == 0.0 && Rotation.Z.Z == 1.0
		&& Scale.X == 1.0 && Scale.Y == 1.0 && Scale.Z == 1.0;
	const FFoliageVector Local = FFoliageGeometry::ToLocal(Placement, Delta);
	const FFoliageVector& R = Profile.RadiiMetres;
	const FFoliageVector Scaled{Local.X / R.X, Local.Y / R.Y, Local.Z / R.Z};
	const double Length = FFoliageGeometry::Length(Scaled);
	if (Length == 0.0)
	{
		return {{}, Length, Local.Z};
	}
	return {{Scaled.X / Length, Scaled.Y / Length, Scaled.Z / Length}, Length, Local.Z,
		bIsIdentity, FFoliageFusedMath::HasNativeFma()};
}

#if defined(_MSC_VER)
__forceinline
#endif
bool FFoliageIntersections::ClipUnitSphere(
	const FFoliageVector& From, const FFoliageChordDirection& Direction, FFoliageInterval& Interval) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_SphereInterval);
	if (Direction.Length == 0.0)
	{
		return FFoliageGeometry::Dot(From, From) < 1.0;
	}
	const FFoliageVector& D = Direction.Unit;
	const double Projection = -FFoliageGeometry::Dot(From, D);
	const FFoliageVector Nearest = FFoliageFusedMath::Project(From, D, Projection, Direction.bHasNativeFma);
	const double RadiusSquared = 1.0 - FFoliageGeometry::Dot(Nearest, Nearest);
	if (!(RadiusSquared > 0.0))
	{
		return false;
	}
	const double HalfChord = FFoliageFusedMath::SqrtPositive(RadiusSquared);
	Interval.First = std::max(Interval.First, (Projection - HalfChord) / Direction.Length);
	Interval.Last = std::min(Interval.Last, (Projection + HalfChord) / Direction.Length);
	return Interval.First < Interval.Last;
}

FFoliageRayChord FFoliageIntersections::PrepareChord(const FFoliagePlacement& Placement,
	const FFoliageProfile& Profile, const FFoliageVector& From, const FFoliageChordDirection& Direction) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_EllipsoidSolve);
	const FFoliageVector Offset = FFoliageGeometry::Subtract(From, Placement.CentreMetres);
	const FFoliageVector Local = Direction.bIsIdentity ? Offset : FFoliageGeometry::ToLocal(Placement, Offset);
	const FFoliageVector& R = Profile.RadiiMetres;
	const FFoliageVector Unit{Local.X / R.X, Local.Y / R.Y, Local.Z / R.Z};
	FFoliageInterval Interval;
	FFoliageRayChord Chord{};
	Chord.bHasHit = ClipUnitSphere(Unit, Direction, Interval);
	Chord.First = Interval.First;
	Chord.Last = Interval.Last;
	if (Chord.bHasHit)
	{
		Chord.HeightDirection = (Direction.LocalZ > 0.0) - (Direction.LocalZ < 0.0);
		Chord.bIsBelowSplit = Local.Z < Profile.SplitHeightMetres;
		if (Chord.HeightDirection != 0)
		{
			Chord.Split = (Profile.SplitHeightMetres - Local.Z) / Direction.LocalZ;
		}
	}
	return Chord;
}

bool FFoliageIntersections::ClipSlab(FFoliageInterval& I, const double P, const double D,
	const double Min, const double Max) noexcept
{
	if (D == 0.0)
	{
		return P >= Min && P < Max;
	}
	const double A = (Min - P) / D;
	const double B = (Max - P) / D;
	I.First = std::max(I.First, std::min(A, B));
	I.Last = std::min(I.Last, std::max(A, B));
	return I.First < I.Last;
}

double FFoliageIntersections::MediumDepth(const FFoliageMedium& M, const FFoliageSegment& S) noexcept
{
	FFoliageInterval Interval;
	if (!ClipSlab(Interval, S.From.X, S.Delta.X, M.MinMetres.X, M.MaxMetres.X)
		|| !ClipSlab(Interval, S.From.Y, S.Delta.Y, M.MinMetres.Y, M.MaxMetres.Y)
		|| !ClipSlab(Interval, S.From.Z, S.Delta.Z, M.MinMetres.Z, M.MaxMetres.Z))
	{
		return 0.0;
	}
	return (Interval.Last - Interval.First) * S.Length * M.Sigma;
}
}
