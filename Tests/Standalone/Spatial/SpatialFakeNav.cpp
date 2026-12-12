#include "SpatialFakeNav.h"
#include "Spatial/SpatialLimits.h"
#include <cmath>

namespace Nexus::Spatial::Tests
{
ESpatialStatus FSpatialFakeNav::Publish(const FSpatialRevision& Revision) noexcept
{
	const FSpatialBoundary Edges[]
	{
		{2, NearPolygon, {-4, -4, 0}, {-2.5, -4, 0}, ESpatialBoundaryKind::DropOff},
		{1, WallPolygon, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle},
	};
	return Publish(Revision, Edges);
}

ESpatialStatus FSpatialFakeNav::Publish(const FSpatialRevision& Revision, std::span<const FSpatialBoundary> Edges) noexcept
{
	return FSpatialNavSnapshot::Create(Revision, Edges, Active);
}

ESpatialStatus FSpatialFakeNav::CheckRevision(const FSpatialRevision& Revision) const noexcept
{
	if (!Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!Active)
	{
		return ESpatialStatus::Unavailable;
	}
	return Revision == Active->GetRevision() ? ESpatialStatus::Ready : ESpatialStatus::StaleRevision;
}

ESpatialStatus FSpatialFakeNav::AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept
{
	const ESpatialStatus Status = CheckRevision(Revision);
	if (Status == ESpatialStatus::Ready)
	{
		Out = Active;
	}
	return Status;
}

ESpatialStatus FSpatialFakeNav::Project(const FSpatialRevision& Revision, const FSpatialProjection& Request,
	FSpatialNavLocation& Out) noexcept
{
	const ESpatialStatus Status = CheckRevision(Revision);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	if (!Request.Position.IsFinite() || !std::isfinite(Request.MaxDistance) || Request.MaxDistance < 0.0)
	{
		return ESpatialStatus::InvalidInput;
	}
	const FSpatialPoint& Point = Request.Position;
	if (Point.Y < -4.0 || Point.Y > 4.0 || std::abs(Point.Z) > Request.MaxDistance)
	{
		return ESpatialStatus::Empty;
	}
	if (Point.X >= -4.0 && Point.X < 0.0)
	{
		constexpr double NorthStrip = 0.8;
		const std::uint64_t Connected = Point.X <= -2.5 ? NearPolygon : WallPolygon;
		const std::uint64_t Polygon = bSeparatesNorthStrip && Point.Y >= NorthStrip ? IslandPolygon : Connected;
		Out = {{Point.X + ProjectionOffset, Point.Y, 0.0}, Polygon};
		return ESpatialStatus::Ready;
	}
	if (Point.X >= 3.0 && Point.X <= 5.0)
	{
		Out = {{Point.X, Point.Y, 0.0}, IslandPolygon};
		return ESpatialStatus::Ready;
	}
	return ESpatialStatus::Empty;
}

ESpatialStatus FSpatialFakeNav::TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
	std::span<FSpatialPathResult> Results) noexcept
{
	const ESpatialStatus Status = CheckRevision(Revision);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	const ESpatialStatus Validation = Request.Validate(Results.size(), Revision);
	if (Validation != ESpatialStatus::Ready)
	{
		return Validation;
	}
	const bool bIsConnectedOrigin = Request.Origin.Polygon == NearPolygon || Request.Origin.Polygon == WallPolygon;
	const std::size_t RequiredNodes = bIsConnectedOrigin ? ConnectedNodes : 1;
	if (RequiredNodes > Request.MaxSearchNodes)
	{
		return ESpatialStatus::SearchBudgetExhausted;
	}
	for (std::size_t Index = 0; Index < Request.Destinations.size(); ++Index)
	{
		const FSpatialNavLocation& Goal = Request.Destinations[Index];
		const FSpatialPathResult Cost = Request.Path.Measure({Request.Origin.Position, Goal.Position});
		const bool bIsConnectedGoal = Goal.Polygon == NearPolygon || Goal.Polygon == WallPolygon;
		const bool bIsReachable = (Goal.Polygon == Request.Origin.Polygon || (bIsConnectedOrigin && bIsConnectedGoal))
			&& Cost.bIsReachable && Cost.Cost <= Request.MaxCost;
		Results[Index] = bIsReachable ? Cost : FSpatialPathResult{};
	}
	return ESpatialStatus::Ready;
}
}
