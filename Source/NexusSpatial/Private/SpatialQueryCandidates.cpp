#include "SpatialQueryJobData.h"
#include "SpatialTrace.h"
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
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryCandidates);
	const ESpatialStatus Status = Request.Overwatch ? CollectOverwatch()
		: (Request.Cover ? CollectCover() : CollectRing());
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
		FSpatialQueryCandidate Candidate;
		Candidate.Row.Key = {ESpatialQuerySource::Cover, Point.Key};
		Candidate.Row.Location = Point.Location;
		Candidate.Diagnostic = RecordCandidate(Candidate.Row.Key, Point.Location);
		if (std::ranges::find(Request.ExcludedCover, Point.Key) != Request.ExcludedCover.end())
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::Excluded);
			continue;
		}
		if (Request.Definition.Kind == ESpatialQueryKind::FindFiringPosition && Point.Peeks == 0)
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::MissingPeek);
			continue;
		}
		const double Coverage = FSpatialQueryCoverage::FromMask(Point, Request.Target);
		if (Coverage < Request.Definition.MinCoverage)
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::BelowCoverage);
			continue;
		}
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

void FSpatialQueryJobData::BuildRingProjections() noexcept
{
	constexpr double MinRadiusFraction = 0.5;
	constexpr double MaxRadiusFraction = 0.9;
	const auto& Origin = Request.Origin.Position;
	ProjectionCount = FSpatialDirections::Planar.size();
	for (std::size_t Index = 0; Index < ProjectionCount; ++Index)
	{
		const auto& Direction = FSpatialDirections::Planar[Index];
		const double DistanceFromOrigin = (Index % 2 == 0 ? MinRadiusFraction : MaxRadiusFraction) * Request.Definition.Radius;
		const FSpatialPoint Desired{Origin.X + Direction.X * DistanceFromOrigin,
			Origin.Y + Direction.Y * DistanceFromOrigin, Origin.Z};
		ProjectionCandidates[Index] = {};
		ProjectionCandidates[Index].Row.Key = {ESpatialQuerySource::NavRing, {0, static_cast<std::uint32_t>(Index)}};
		ProjectionCandidates[Index].Row.Location.Position = Desired;
	}
}
ESpatialStatus FSpatialQueryJobData::CollectRing() noexcept
{
	BuildRingProjections();
	for (auto Candidate : std::span{ProjectionCandidates}.first(ProjectionCount))
	{
		++Stats.Generated;
		Candidate.Diagnostic = RecordCandidate(Candidate.Row.Key, Candidate.Row.Location);
		const FSpatialProjection Projection{Candidate.Row.Location.Position, 2.0};
		FSpatialNavLocation Location;
		++Stats.Projections;
		auto Status = Navigation->Project(Request.Revision, Projection, Location);
		if (Status == ESpatialStatus::Pending) { Status = ESpatialStatus::Failed; }
		Status = AcceptRingProjection(Candidate, Projection, Status, Location);
		if (Status != ESpatialStatus::Ready) { return Status; }
	}
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryJobData::AcceptRingProjection(FSpatialQueryCandidate Candidate, const FSpatialProjection& Projection,
	ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept
{
	if (Status == ESpatialStatus::Empty)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::ProjectionRejected);
		return ESpatialStatus::Ready;
	}
	if (Status != ESpatialStatus::Ready) { return Status; }
	if (Location.Polygon == 0 || !IsPositionValid(Location.Position)) { return ESpatialStatus::Failed; }
	Candidate.Row.Location = Location;
	RecordNavigation(Candidate);
	if (Distance(Projection.Position, Location.Position) > Projection.MaxDistance)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::ProjectionRejected);
		return ESpatialStatus::Ready;
	}
	for (const auto& Existing : std::span{Candidates}.first(CandidateCount))
	{
		if (Existing.Row.Location.Polygon == Location.Polygon && Existing.Row.Location.Position == Location.Position)
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::DuplicatePosition);
			return ESpatialStatus::Ready;
		}
	}
	return Append(Candidate);
}

ESpatialStatus FSpatialQueryJobData::BeginAsyncGenerate() noexcept
{
	if (Request.Overwatch) { BuildOverwatchProjections(); }
	else if (Request.Cover) { return Generate(); }
	else { BuildRingProjections(); }
	ProjectionCursor = 0;
	bProjectionPrepared = false;
	if (ProjectionCount == 0) { return ESpatialStatus::Empty; }
	(void)PrepareAsyncProjection();
	return ESpatialStatus::Pending;
}
FSpatialProjection FSpatialQueryJobData::PrepareAsyncProjection() noexcept
{
	auto& Candidate = ProjectionCandidates[ProjectionCursor];
	if (!bProjectionPrepared)
	{
		++Stats.Generated;
		Candidate.Diagnostic = RecordCandidate(Candidate.Row.Key, Candidate.Row.Location);
		bProjectionPrepared = true;
	}
	return {Candidate.Row.Location.Position, Request.Overwatch ? Request.Overwatch->Definition.ProjectionDistance : 2.0};
}
ESpatialStatus FSpatialQueryJobData::AcceptAsyncProjection(ESpatialStatus Status, const FSpatialNavLocation& Location) noexcept
{
	const auto Projection = PrepareAsyncProjection();
	const auto Candidate = ProjectionCandidates[ProjectionCursor];
	const auto Accepted = Request.Overwatch ? AcceptOverwatchProjection(Candidate, Projection, Status, Location)
		: AcceptRingProjection(Candidate, Projection, Status, Location);
	if (Accepted != ESpatialStatus::Ready) { return Accepted; }
	++ProjectionCursor;
	bProjectionPrepared = false;
	if (ProjectionCursor != ProjectionCount)
	{
		(void)PrepareAsyncProjection();
		return ESpatialStatus::Pending;
	}
	if (CandidateCount == 0) { return ESpatialStatus::Empty; }
	Stage = ESpatialQueryStage::Navigation;
	return ESpatialStatus::Pending;
}

ESpatialStatus FSpatialQueryJobData::Append(const FSpatialQueryCandidate& Candidate) noexcept
{
	const double Displacement = Distance(Request.Origin.Position, Candidate.Row.Location.Position);
	if (Displacement > Request.Definition.Radius)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::OutsideRadius);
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
