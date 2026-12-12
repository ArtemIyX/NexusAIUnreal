#include "SpatialQueryJobData.h"
#include "SpatialDirections.h"
#include <algorithm>
#include <limits>

namespace Nexus::Spatial
{
class FSpatialQueryCoverage
{
public:
	[[nodiscard]] static double FromMask(const FSpatialCoverPoint& Point, const FSpatialPoint& Target) noexcept
	{
		const double X = Target.X - Point.Location.Position.X;
		const double Y = Target.Y - Point.Location.Position.Y;
		if (X == 0.0 && Y == 0.0)
		{
			return 0.0;
		}
		std::size_t Best = 0;
		double BestDot = -std::numeric_limits<double>::infinity();
		for (std::size_t Index = 0; Index < FSpatialDirections::Planar.size(); ++Index)
		{
			const FSpatialPoint& Direction = FSpatialDirections::Planar[Index];
			const double Dot = Direction.X * X + Direction.Y * Y;
			if (Dot > BestDot)
			{
				BestDot = Dot;
				Best = Index;
			}
		}
		if ((Point.CoveredDirections & (1U << Best)) != 0)
		{
			return 1.0;
		}
		constexpr std::size_t Count = FSpatialDirections::Planar.size();
		const std::size_t Previous = (Best + Count - 1) % Count;
		const std::size_t Next = (Best + 1) % Count;
		const unsigned int Neighbors = (1U << Previous) | (1U << Next);
		return (Point.CoveredDirections & Neighbors) != 0 ? 0.5 : 0.0;
	}
};

ESpatialStatus FSpatialQueryJobData::Generate() noexcept
{
	const ESpatialStatus Status = Request.Cover ? CollectCover() : CollectRing();
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	if (CandidateCount == 0)
	{
		return ESpatialStatus::Empty;
	}
	Stage = ESpatialQueryStage::Navigation;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialQueryJobData::CollectCover() noexcept
{
	for (const FSpatialCoverPoint& Point : Request.Cover->GetPoints())
	{
		++Stats.Generated;
		if ((Request.Definition.Kind == ESpatialQueryKind::FindFiringPosition && Point.Peeks == 0)
			|| std::ranges::find(Request.ExcludedCover, Point.Key) != Request.ExcludedCover.end())
		{
			continue;
		}
		const double Coverage = FSpatialQueryCoverage::FromMask(Point, Request.Target);
		if (Coverage < Request.Definition.MinCoverage)
		{
			continue;
		}
		FSpatialQueryCandidate Candidate;
		Candidate.Row.Key = {ESpatialQuerySource::Cover, Point.Key};
		Candidate.Row.Location = Point.Location;
		Candidate.Normal = Point.WalkableNormal;
		Candidate.Obstacle = Point.Obstacle;
		Candidate.Peeks = Point.Peeks;
		Candidate.Coverage = Coverage;
		Candidate.Protection = static_cast<double>(Point.Protection) / std::numeric_limits<std::uint8_t>::max();
		const ESpatialStatus Status = Append(Candidate);
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryJobData::CollectRing() noexcept
{
	constexpr double MinRadiusFraction = 0.5;
	constexpr double MaxRadiusFraction = 0.9;
	constexpr double ProjectionLimit = 2.0;
	const FSpatialPoint& Origin = Request.Origin.Position;
	for (std::size_t Index = 0; Index < FSpatialDirections::Planar.size(); ++Index)
	{
		++Stats.Generated;
		const FSpatialPoint& Direction = FSpatialDirections::Planar[Index];
		const double DistanceFromOrigin = (Index % 2 == 0 ? MinRadiusFraction : MaxRadiusFraction) * Request.Definition.Radius;
		const FSpatialPoint Desired{Origin.X + Direction.X * DistanceFromOrigin,
			Origin.Y + Direction.Y * DistanceFromOrigin, Origin.Z};
		FSpatialNavLocation Location;
		++Stats.Projections;
		const ESpatialStatus Status = Navigation->Project(Request.Revision, {Desired, ProjectionLimit}, Location);
		if (Status == ESpatialStatus::Empty)
		{
			continue;
		}
		if (Status != ESpatialStatus::Ready)
		{
			return Status == ESpatialStatus::Pending ? ESpatialStatus::Failed : Status;
		}
		if (Location.Polygon == 0 || !IsPositionValid(Location.Position))
		{
			return ESpatialStatus::Failed;
		}
		if (Distance(Desired, Location.Position) > ProjectionLimit)
		{
			continue;
		}
		bool bIsDuplicate = false;
		for (const FSpatialQueryCandidate& Existing : std::span{Candidates}.first(CandidateCount))
		{
			bIsDuplicate |= Existing.Row.Location.Polygon == Location.Polygon && Existing.Row.Location.Position == Location.Position;
		}
		if (bIsDuplicate)
		{
			continue;
		}
		FSpatialQueryCandidate Candidate;
		Candidate.Row.Key = {ESpatialQuerySource::NavRing, {0, static_cast<std::uint32_t>(Index)}};
		Candidate.Row.Location = Location;
		const ESpatialStatus Added = Append(Candidate);
		if (Added != ESpatialStatus::Ready)
		{
			return Added;
		}
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialQueryJobData::Append(const FSpatialQueryCandidate& Candidate) noexcept
{
	const double Displacement = Distance(Request.Origin.Position, Candidate.Row.Location.Position);
	if (Displacement > Request.Definition.Radius)
	{
		return ESpatialStatus::Ready;
	}
	if (CandidateCount == Request.Definition.CandidateLimit)
	{
		return ESpatialStatus::Capacity;
	}
	FSpatialQueryCandidate& NewCandidate = Candidates[CandidateCount++];
	NewCandidate = Candidate;
	NewCandidate.Proximity = 1.0 - Displacement / Request.Definition.Radius;
	++Stats.CheapQualified;
	return ESpatialStatus::Ready;
}
}
