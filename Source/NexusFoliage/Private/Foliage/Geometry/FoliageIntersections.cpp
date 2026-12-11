#include "Geometry/FoliageIntersections.h"
#include "Foliage/Data/Structs/FoliageMedium.h"
#include "Geometry/FoliageGeometry.h"
#include "Geometry/FoliageRayChord.h"
#include "Profiling/FoliageInsights.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Foliage
{
FFoliageSegment FFoliageIntersections::NormalizeEllipsoid(
	const FFoliageSegment& Local, const FFoliageProfile& Profile) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_NormalizeEllipsoid);
	const FFoliageVector& R = Profile.RadiiMetres;
	const FFoliageVector& P = Local.From;
	const FFoliageVector& D = Local.Delta;
	const FFoliageVector Delta{D.X / R.X, D.Y / R.Y, D.Z / R.Z};
	return {{P.X / R.X, P.Y / R.Y, P.Z / R.Z}, Delta, FFoliageGeometry::Length(Delta)};
}

bool FFoliageIntersections::ClipUnitSphere(const FFoliageSegment& Unit, FFoliageInterval& Interval) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_SphereInterval);
	if (Unit.Length == 0.0)
	{
		return FFoliageGeometry::Dot(Unit.From, Unit.From) < 1.0;
	}
	const FFoliageVector D{Unit.Delta.X / Unit.Length, Unit.Delta.Y / Unit.Length, Unit.Delta.Z / Unit.Length};
	const double Projection = -FFoliageGeometry::Dot(Unit.From, D);
	const FFoliageVector Nearest{
		std::fma(Projection, D.X, Unit.From.X), std::fma(Projection, D.Y, Unit.From.Y),
		std::fma(Projection, D.Z, Unit.From.Z)};
	const double RadiusSquared = 1.0 - FFoliageGeometry::Dot(Nearest, Nearest);
	if (!(RadiusSquared > 0.0))
	{
		return false;
	}
	const double HalfChord = std::sqrt(RadiusSquared);
	Interval.First = std::max(Interval.First, (Projection - HalfChord) / Unit.Length);
	Interval.Last = std::min(Interval.Last, (Projection + HalfChord) / Unit.Length);
	return Interval.First < Interval.Last;
}

double FFoliageIntersections::GetLowFraction(const FFoliageRayChord& Chord, const FFoliageInterval& Interval) noexcept
{
	if (Chord.HeightDirection == 0)
	{
		return Chord.bIsBelowSplit ? Interval.Last - Interval.First : 0.0;
	}
	const double Split = std::clamp(Chord.Split, Interval.First, Interval.Last);
	return Chord.HeightDirection > 0 ? Split - Interval.First : Interval.Last - Split;
}

FFoliageRayChord FFoliageIntersections::PrepareChord(
	const FFoliagePlacement& Placement, const FFoliageProfile& Profile, const FFoliageSegment& Segment) noexcept
{
	NEXUS_FOLIAGE_DETAIL(NexusFoliage_EllipsoidSolve);
	const FFoliageSegment Local{
		FFoliageGeometry::ToLocal(Placement, FFoliageGeometry::Subtract(Segment.From, Placement.CentreMetres)),
		FFoliageGeometry::ToLocal(Placement, Segment.Delta)};
	FFoliageInterval Interval;
	FFoliageRayChord Chord{};
	Chord.bHasHit = ClipUnitSphere(NormalizeEllipsoid(Local, Profile), Interval);
	Chord.First = Interval.First;
	Chord.Last = Interval.Last;
	if (Chord.bHasHit)
	{
		Chord.HeightDirection = (Local.Delta.Z > 0.0) - (Local.Delta.Z < 0.0);
		Chord.bIsBelowSplit = Local.From.Z < Profile.SplitHeightMetres;
		if (Chord.HeightDirection != 0)
		{
			Chord.Split = (Profile.SplitHeightMetres - Local.From.Z) / Local.Delta.Z;
		}
	}
	return Chord;
}

double FFoliageIntersections::ChordDepth(
	const FFoliageRayChord& Chord, const FFoliageProfile& Profile, const FFoliageInterval& Interval) noexcept
{
	const FFoliageInterval Clipped{
		std::max(Interval.First, Chord.First), std::min(Interval.Last, Chord.Last)};
	if (!(Clipped.First < Clipped.Last))
	{
		return 0.0;
	}
	const double Low = GetLowFraction(Chord, Clipped);
	const double High = (Clipped.Last - Clipped.First) - Low;
	return Low * Profile.SigmaLow + High * Profile.SigmaHigh;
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
