#include "SpatialQueryJobData.h"
#include "SpatialDirections.h"
#include "SpatialOverwatchCandidate.h"
#include <algorithm>
#include <limits>
#include <tuple>

namespace Nexus::Spatial
{
class FSpatialOverwatchShortlist
{
public:
	void CollectTerrain(const FSpatialQueryRequest& Request) noexcept;
	void CollectCover(const FSpatialQueryRequest& Request) noexcept;
	[[nodiscard]] std::span<const FSpatialOverwatchCandidate> GetCandidates() const noexcept
	{
		return std::span{Candidates}.first(Count);
	}
	[[nodiscard]] static double SquaredDistance(const FSpatialPoint& A, const FSpatialPoint& B) noexcept;
	[[nodiscard]] static bool PrefersKey(const FSpatialQueryKey& A, const FSpatialQueryKey& B) noexcept;

private:
	static constexpr std::size_t Limit = FSpatialOverwatchDefinition::MaxCandidates;
	void Add(const FSpatialOverwatchCandidate& Candidate, double RadiusSquared) noexcept;
	[[nodiscard]] static bool Precedes(const FSpatialOverwatchCandidate& A, const FSpatialOverwatchCandidate& B) noexcept;
	[[nodiscard]] static bool FacesObservation(std::uint16_t Mask, const FSpatialPoint& Position,
		std::span<const FSpatialObservationSample> Samples) noexcept;
	[[nodiscard]] static bool FacesSample(std::uint16_t Mask, const FSpatialPoint& Position, const FSpatialPoint& Aim) noexcept;

	std::array<FSpatialOverwatchCandidate, Limit> Candidates;
	std::size_t Count = 0;
};

double FSpatialOverwatchShortlist::SquaredDistance(const FSpatialPoint& A, const FSpatialPoint& B) noexcept
{
	const double X = A.X - B.X;
	const double Y = A.Y - B.Y;
	const double Z = A.Z - B.Z;
	return X * X + Y * Y + Z * Z;
}

bool FSpatialOverwatchShortlist::PrefersKey(const FSpatialQueryKey& A, const FSpatialQueryKey& B) noexcept
{
	if (A.Source != B.Source)
	{
		return A.Source == ESpatialQuerySource::TerrainCrest;
	}
	return std::tie(A.Point.Edge, A.Point.Sample) < std::tie(B.Point.Edge, B.Point.Sample);
}

bool FSpatialOverwatchShortlist::Precedes(const FSpatialOverwatchCandidate& A, const FSpatialOverwatchCandidate& B) noexcept
{
	if (A.bFacesObservation != B.bFacesObservation)
	{
		return A.bFacesObservation;
	}
	if (A.SquaredDistance != B.SquaredDistance)
	{
		return A.SquaredDistance < B.SquaredDistance;
	}
	return PrefersKey(A.Key, B.Key);
}

bool FSpatialOverwatchShortlist::FacesSample(std::uint16_t Mask, const FSpatialPoint& Position, const FSpatialPoint& Aim) noexcept
{
	const double X = Aim.X - Position.X;
	const double Y = Aim.Y - Position.Y;
	if (X == 0.0 && Y == 0.0)
	{
		return false;
	}
	double BestDot = -std::numeric_limits<double>::infinity();
	std::size_t Best = 0;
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
	return (Mask & (1U << Best)) != 0;
}

bool FSpatialOverwatchShortlist::FacesObservation(std::uint16_t Mask, const FSpatialPoint& Position,
	std::span<const FSpatialObservationSample> Samples) noexcept
{
	for (const FSpatialObservationSample& Sample : Samples)
	{
		if (FacesSample(Mask, Position, Sample.Aim))
		{
			return true;
		}
	}
	return false;
}

void FSpatialOverwatchShortlist::Add(const FSpatialOverwatchCandidate& Candidate, double RadiusSquared) noexcept
{
	if (Candidate.SquaredDistance > RadiusSquared)
	{
		return;
	}
	const std::span<FSpatialOverwatchCandidate> Occupied = std::span{Candidates}.first(Count);
	const std::size_t Position = static_cast<std::size_t>(std::ranges::lower_bound(Occupied, Candidate, &Precedes) - Occupied.begin());
	if (Position == Limit)
	{
		return;
	}
	const std::size_t Retained = std::min(Count, Limit - 1);
	std::move_backward(Candidates.begin() + Position, Candidates.begin() + Retained, Candidates.begin() + Retained + 1);
	Candidates[Position] = Candidate;
	Count = std::min(Count + 1, Limit);
}

void FSpatialOverwatchShortlist::CollectTerrain(const FSpatialQueryRequest& Request) noexcept
{
	const FSpatialOverwatchRequest& Overwatch = *Request.Overwatch;
	if (!Overwatch.Terrain)
	{
		return;
	}
	const FSpatialTerrainGrid& Grid = Overwatch.Terrain->GetGrid();
	const std::span<const FSpatialTerrainCell> Cells = Overwatch.Terrain->GetCells();
	const double RadiusSquared = Overwatch.Definition.Radius * Overwatch.Definition.Radius;
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		const FSpatialTerrainCell& Cell = Cells[Index];
		if (!Cell.bHasHeight || Cell.MilitaryCrestFacing == 0)
		{
			continue;
		}
		const FSpatialPoint Position{Grid.OriginX + (static_cast<double>(Index % Grid.Width) + 0.5) * Grid.CellSize,
			Grid.OriginY + (static_cast<double>(Index / Grid.Width) + 0.5) * Grid.CellSize, Cell.Height};
		const double DistanceSquared = SquaredDistance(Request.Origin.Position, Position);
		if (DistanceSquared > RadiusSquared)
		{
			continue;
		}
		const FSpatialQueryKey Key{ESpatialQuerySource::TerrainCrest, {0, static_cast<std::uint32_t>(Index)}};
		Add({Key, Position, DistanceSquared, FacesObservation(Cell.MilitaryCrestFacing, Position, Overwatch.Samples)}, RadiusSquared);
	}
}

void FSpatialOverwatchShortlist::CollectCover(const FSpatialQueryRequest& Request) noexcept
{
	if (!Request.Cover)
	{
		return;
	}
	const double RadiusSquared = Request.Overwatch->Definition.Radius * Request.Overwatch->Definition.Radius;
	for (const FSpatialCoverPoint& Point : Request.Cover->GetPoints())
	{
		if (std::ranges::find(Request.ExcludedCover, Point.Key) == Request.ExcludedCover.end())
		{
			const FSpatialPoint& Position = Point.Location.Position;
			Add({{ESpatialQuerySource::Cover, Point.Key}, Position, SquaredDistance(Request.Origin.Position, Position)}, RadiusSquared);
		}
	}
}

void FSpatialQueryJobData::ConfigureOverwatch() noexcept
{
	FSpatialOverwatchRequest& Overwatch = *Request.Overwatch;
	std::ranges::copy(Overwatch.Samples, ObservationSamples.begin());
	Overwatch.Samples = std::span{ObservationSamples}.first(Overwatch.Samples.size());
	WeightTotal = Overwatch.GetWeightSum();

	// The scheduler consumes the same bounded nav and packet settings for all query shapes.
	const FSpatialOverwatchDefinition& Definition = Overwatch.Definition;
	Request.Definition.Id = Definition.Id;
	Request.Definition.Radius = Definition.Radius;
	Request.Definition.MaxPathCost = Definition.MaxPathCost;
	Request.Definition.ResultLimit = Definition.ResultLimit;
	Request.Definition.TopK = FSpatialQueryLimits::MaxPacketCandidates;
	Request.Definition.RayLimit = Definition.RayLimit;
	Request.Definition.SearchNodeLimit = Definition.SearchNodeLimit;
}

void FSpatialQueryJobData::BuildOverwatchProjections() noexcept
{
	static_assert(FSpatialOverwatchDefinition::MaxCandidates <= FSpatialQueryLimits::MaxCandidates);
	FSpatialOverwatchShortlist Terrain;
	FSpatialOverwatchShortlist Cover;
	Terrain.CollectTerrain(Request);
	Cover.CollectCover(Request);
	ProjectionCount = 0;
	const std::array Sources{Terrain.GetCandidates(), Cover.GetCandidates()};
	for (std::size_t Index = 0; Index < FSpatialOverwatchDefinition::MaxCandidates; ++Index)
	{
		bool bHasCandidate = false;
		for (std::span<const FSpatialOverwatchCandidate> Source : Sources)
		{
			if (Index >= Source.size() || ProjectionCount == FSpatialOverwatchDefinition::MaxCandidates)
			{
				continue;
			}
			bHasCandidate = true;
			const FSpatialOverwatchCandidate& Entry = Source[Index];
			FSpatialQueryCandidate Candidate;
			Candidate.Row.Key = Entry.Key;
			Candidate.Row.Location.Position = Entry.Position;
			ProjectionCandidates[ProjectionCount++] = Candidate;
		}
		if (!bHasCandidate)
		{
			break;
		}
	}
}

ESpatialStatus FSpatialQueryJobData::CollectOverwatch() noexcept
{
	BuildOverwatchProjections();
	for (auto Candidate : std::span{ProjectionCandidates}.first(ProjectionCount))
	{
		++Stats.Generated;
		const auto Status = ProjectOverwatch(Candidate);
		if (Status != ESpatialStatus::Ready) { return Status; }
	}
	return ESpatialStatus::Ready;
}
ESpatialStatus FSpatialQueryJobData::ProjectOverwatch(FSpatialQueryCandidate Candidate) noexcept
{
	Candidate.Diagnostic = RecordCandidate(Candidate.Row.Key, Candidate.Row.Location);
	const FSpatialProjection Projection{Candidate.Row.Location.Position, Request.Overwatch->Definition.ProjectionDistance};
	FSpatialNavLocation Location;
	++Stats.Projections;
	auto Status = Navigation->Project(Request.Revision, Projection, Location);
	if (Status == ESpatialStatus::Pending) { Status = ESpatialStatus::Failed; }
	return AcceptOverwatchProjection(Candidate, Projection, Status, Location);
}
ESpatialStatus FSpatialQueryJobData::AcceptOverwatchProjection(FSpatialQueryCandidate Candidate, const FSpatialProjection& Projection,
	ESpatialStatus Status, const FSpatialNavLocation& Projected) noexcept
{
	if (Status == ESpatialStatus::Empty)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::ProjectionRejected);
		return ESpatialStatus::Ready;
	}
	if (Status != ESpatialStatus::Ready)
	{
		return Status == ESpatialStatus::Pending ? ESpatialStatus::Failed : Status;
	}
	Candidate.Row.Location = Projected;
	const FSpatialNavLocation& Location = Candidate.Row.Location;
	if (!IsPositionValid(Location.Position) || Location.Polygon == 0)
	{
		return ESpatialStatus::Failed;
	}
	RecordNavigation(Candidate);
	if (Distance(Projection.Position, Location.Position) > Projection.MaxDistance)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::ProjectionRejected);
		return ESpatialStatus::Ready;
	}
	if (Distance(Request.Origin.Position, Location.Position) > Request.Definition.Radius)
	{
		RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::OutsideRadius);
		return ESpatialStatus::Ready;
	}
	for (FSpatialQueryCandidate& Existing : std::span{Candidates}.first(CandidateCount))
	{
		if (Existing.Row.Location.Position != Location.Position || Existing.Row.Location.Polygon != Location.Polygon)
		{
			continue;
		}
		if (FSpatialOverwatchShortlist::PrefersKey(Candidate.Row.Key, Existing.Row.Key))
		{
			RecordDisposition(Existing.Diagnostic, ESpatialQueryDisposition::DuplicatePosition);
			Existing = Candidate;
		}
		else
		{
			RecordDisposition(Candidate.Diagnostic, ESpatialQueryDisposition::DuplicatePosition);
		}
		return ESpatialStatus::Ready;
	}
	Candidates[CandidateCount++] = Candidate;
	++Stats.CheapQualified;
	return ESpatialStatus::Ready;
}
}
