#include "Spatial/SpatialCoverGenerator.h"
#include "SpatialTrace.h"
#include "Spatial/SpatialCoverPeek.h"
#include <cmath>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialCoverGenerator::CollectSamples(INavQuery& Nav) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_CoverSample);
	std::size_t Attempted = 0;
	for (const FSpatialBoundary& Edge : Navigation->GetBoundaries())
	{
		if (Edge.Kind == ESpatialBoundaryKind::DropOff)
		{
			continue;
		}
		const ESpatialStatus Status = SampleEdge(Nav, Edge, Attempted);
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialCoverGenerator::SampleEdge(INavQuery& Nav, const FSpatialBoundary& Edge, std::size_t& Attempted) noexcept
{
	const double DX = Edge.End.X - Edge.Start.X;
	const double DY = Edge.End.Y - Edge.Start.Y;
	const double Length = std::hypot(DX, DY);
	if (!std::isfinite(Length) || Length <= 0.0)
	{
		return ESpatialStatus::InvalidInput;
	}
	const double Needed = std::ceil(Length / Config.Spacing);
	if (!std::isfinite(Needed) || Needed > static_cast<double>(Samples.size() - Attempted))
	{
		return ESpatialStatus::Capacity;
	}
	const std::size_t Count = static_cast<std::size_t>(Needed > 0.0 ? Needed : 1.0);
	if (Count > Samples.size() - Attempted)
	{
		return ESpatialStatus::Capacity;
	}
	Attempted += Count;
	const FSpatialPoint Normal{-DY / Length, DX / Length, 0.0};
	for (std::size_t Ordinal = 0; Ordinal < Count; ++Ordinal)
	{
		const double Fraction = (static_cast<double>(Ordinal) + 0.5) / static_cast<double>(Count);
		const FSpatialPoint Position{std::lerp(Edge.Start.X, Edge.End.X, Fraction) + Config.StandOff * Normal.X,
			std::lerp(Edge.Start.Y, Edge.End.Y, Fraction) + Config.StandOff * Normal.Y, std::lerp(Edge.Start.Z, Edge.End.Z, Fraction)};
		const FSpatialCoverSample Sample{.Key = {Edge.Id, static_cast<std::uint32_t>(Ordinal)},
			.Location = {Position, 0}, .Normal = Normal};
		const ESpatialStatus Status = ProjectSample(Nav, Edge, Sample);
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialCoverGenerator::ProjectSample(INavQuery& Nav, const FSpatialBoundary& Edge, FSpatialCoverSample Sample) noexcept
{
	const FSpatialPoint Desired = Sample.Location.Position;
	const ESpatialStatus Status = ProjectWalkable(Nav, Edge, Sample.Normal, Desired, Sample.Location);
	if (Status == ESpatialStatus::Empty)
	{
		return ESpatialStatus::Ready;
	}
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	const ESpatialStatus LateralStatus = ProjectLateral(Nav, Edge, Sample);
	if (LateralStatus == ESpatialStatus::Ready)
	{
		Samples[SampleCount++] = Sample;
	}
	return LateralStatus;
}

ESpatialStatus FSpatialCoverGenerator::ProjectLateral(INavQuery& Nav, const FSpatialBoundary& Edge, FSpatialCoverSample& Sample) noexcept
{
	constexpr double PeekOffset = 0.6;
	const FSpatialPoint& Base = Sample.Location.Position;
	for (std::size_t Index = 0; Index < Sample.Lateral.size(); ++Index)
	{
		const double Offset = Index == 0 ? PeekOffset : -PeekOffset;
		const FSpatialPoint Desired{Base.X + Sample.Normal.Y * Offset, Base.Y - Sample.Normal.X * Offset, Base.Z};
		FSpatialNavLocation& Destination = Sample.Lateral[Index];
		const ESpatialStatus Status = ProjectWalkable(Nav, Edge, Sample.Normal, Desired, Destination);
		if (Status == ESpatialStatus::Empty)
		{
			continue;
		}
		if (Status != ESpatialStatus::Ready)
		{
			return Status;
		}
		// A projected point across a polygon boundary does not guarantee a walkable sidestep.
		if (Destination.Polygon != Sample.Location.Polygon)
		{
			continue;
		}
		const ESpatialCoverPeek Side = Index == 0 ? ESpatialCoverPeek::Left : ESpatialCoverPeek::Right;
		Sample.LateralMask |= static_cast<std::uint8_t>(Side);
	}
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialCoverGenerator::ProjectWalkable(INavQuery& Nav, const FSpatialBoundary& Edge,
	const FSpatialPoint& Normal, const FSpatialPoint& Position, FSpatialNavLocation& Out) noexcept
{
	if (!Position.IsFinite())
	{
		return ESpatialStatus::InvalidInput;
	}
	constexpr double ProjectionRadius = 0.35;
	const ESpatialStatus Status = Nav.Project(Navigation->GetRevision(), {Position, ProjectionRadius}, Out);
	if (Status != ESpatialStatus::Ready)
	{
		return Status == ESpatialStatus::Pending ? ESpatialStatus::Failed : Status;
	}
	const FSpatialPoint& Projected = Out.Position;
	if (Out.Polygon == 0 || !Projected.IsFinite())
	{
		return ESpatialStatus::Failed;
	}
	const double Inset = (Projected.X - Edge.Start.X) * Normal.X + (Projected.Y - Edge.Start.Y) * Normal.Y;
	const double Shift = std::hypot(Projected.X - Position.X, Projected.Y - Position.Y, Projected.Z - Position.Z);
	return Inset > 0.0 && Shift <= ProjectionRadius ? ESpatialStatus::Ready : ESpatialStatus::Empty;
}
}
