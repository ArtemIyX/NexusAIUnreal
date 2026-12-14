#include "SpatialFakePhysics.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Spatial::Tests
{
ESpatialStatus FSpatialFakePhysics::SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept
{
	if (Batch.Rays.empty())
	{
		return ESpatialStatus::Empty;
	}
	if (Retained.IsValid() || Batch.Rays.size() > Rays.size() || Generation == std::numeric_limits<std::uint32_t>::max())
	{
		return ESpatialStatus::Capacity;
	}
	for (const FSpatialRay& Ray : Batch.Rays)
	{
		if (!Ray.Start.IsFinite() || !Ray.End.IsFinite() || Ray.Start == Ray.End)
		{
			return ESpatialStatus::InvalidInput;
		}
	}
	if (!Batch.Revision.IsValid())
	{
		return ESpatialStatus::InvalidInput;
	}
	if (!Active.IsValid())
	{
		return ESpatialStatus::Unavailable;
	}
	if (Batch.Revision != Active)
	{
		return ESpatialStatus::StaleRevision;
	}
	Retained = Batch.Revision;
	Count = Batch.Rays.size();
	std::copy(Batch.Rays.begin(), Batch.Rays.end(), Rays.begin());
	bHasFinished = false;
	bIsCancelled = false;
	Out = {0, ++Generation};
	return ESpatialStatus::Pending;
}

FSpatialPoll FSpatialFakePhysics::PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept
{
	if (!Owns(Ticket))
	{
		return {ESpatialStatus::InvalidInput, 0};
	}
	if (!bHasFinished)
	{
		return {ESpatialStatus::Pending, 0};
	}
	if (bIsCancelled)
	{
		Retained = {};
		return {ESpatialStatus::Cancelled, 0};
	}
	if (Retained != Active)
	{
		Retained = {};
		return {ESpatialStatus::StaleRevision, 0};
	}
	if (Results.size() < Count)
	{
		return {ESpatialStatus::Capacity, 0};
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		Results[Index] = Probe(Rays[Index]);
	}
	if (bInjectsInvalidHit)
	{
		Results.front().bIsBlocking = true;
		Results.front().Distance = std::numeric_limits<double>::quiet_NaN();
		bInjectsInvalidHit = false;
	}
	Retained = {};
	return {ESpatialStatus::Ready, Count};
}

void FSpatialFakePhysics::RequestCancel(FSpatialTicket Ticket) noexcept
{
	if (Owns(Ticket))
	{
		++Cancellations;
		bIsCancelled = true;
	}
}

bool FSpatialFakePhysics::Owns(FSpatialTicket Ticket) const noexcept
{
	return Retained.IsValid() && Ticket.IsValid() && Ticket.Slot == 0 && Ticket.Generation == Generation;
}

FSpatialRayHit FSpatialFakePhysics::Probe(const FSpatialRay& Ray) const noexcept
{
	if (bUsesOverwatchScene)
	{
		constexpr double RidgeThresholdY = 0.8;
		constexpr double SouthSampleY = -1.0;
		constexpr double NorthSampleY = 1.0;
		const bool bIsRidge = Ray.Start.Y >= RidgeThresholdY;
		const bool bIsBlocked = Ray.End.Y == (bIsRidge ? SouthSampleY : NorthSampleY);
		return bIsBlocked ? FSpatialRayHit{Ray.Start, {-1, 0, 0}, 0, 7, 3, true} : FSpatialRayHit{};
	}
	if (bAcceptsQueryShelter && Ray.End == ShelterTarget)
	{
		return {Ray.Start, {-1, 0, 0}, 0, 7, 3, true};
	}
	if (bDropsQueryShelter && Ray.End == ShelterTarget && Ray.Start.Y < ShelterMinimumY)
	{
		return {};
	}
	constexpr double FanThreshold = 4.0;
	if (bUsesSparseFan && Ray.Start.Z == Ray.End.Z && Ray.Start.Y != Ray.End.Y
		&& std::hypot(Ray.End.X - Ray.Start.X, Ray.End.Y - Ray.Start.Y) > FanThreshold)
	{
		return {};
	}
	if (Ray.Start.X >= 0.0 || Ray.End.X < 0.0)
	{
		return bUsesCoverScene ? ProbeCoverBlockers(Ray) : FSpatialRayHit{};
	}
	const double T = -Ray.Start.X / (Ray.End.X - Ray.Start.X);
	const FSpatialPoint Point{0.0, std::lerp(Ray.Start.Y, Ray.End.Y, T), std::lerp(Ray.Start.Z, Ray.End.Z, T)};
	const bool bIsLowWall = bUsesCoverScene && Point.Y >= 0.0;
	const double Height = bIsLowWall ? 0.9 : 2.0;
	if (std::abs(Point.Y) > 1.0 || Point.Z < 0.0 || Point.Z > Height)
	{
		return {};
	}
	const bool bIsMixedFan = bMixesStandingMaterial && Ray.Start.Z == 1.15 && Ray.End.X - Ray.Start.X > 4.0
		&& Ray.Start.Y == Ray.End.Y;
	const std::uint64_t Material = bIsLowWall ? 0 : (bIsMixedFan ? 91 : 3);
	const double Distance = std::hypot(Point.X - Ray.Start.X, Point.Y - Ray.Start.Y, Point.Z - Ray.Start.Z);
	return {Point, {-1, 0, 0}, Distance, 7, Material, true};
}

FSpatialRayHit FSpatialFakePhysics::ProbeCoverBlockers(const FSpatialRay& Ray) const noexcept
{
	constexpr double OtherObstacleX = -1.0;
	constexpr double PeekBarrierY = 0.8;
	constexpr std::uint64_t OtherObstacle = 13;
	if (Ray.Start.X > OtherObstacleX && Ray.End.X < OtherObstacleX
		&& Ray.Start.Y == Ray.End.Y && Ray.Start.Z == Ray.End.Z)
	{
		return {{OtherObstacleX, Ray.Start.Y, Ray.Start.Z}, {1, 0, 0}, Ray.Start.X - OtherObstacleX, OtherObstacle, 3, true};
	}
	if (LateralBlockerHeight > 0.0 && Ray.Start.X == Ray.End.X && Ray.Start.Z == Ray.End.Z
		&& Ray.Start.Z <= LateralBlockerHeight && Ray.Start.Y < PeekBarrierY && Ray.End.Y > PeekBarrierY)
	{
		return {{Ray.Start.X, PeekBarrierY, Ray.Start.Z}, {0, -1, 0}, PeekBarrierY - Ray.Start.Y, OtherObstacle, 3, true};
	}
	return ProbeClearanceBlocker(Ray);
}

FSpatialRayHit FSpatialFakePhysics::ProbeClearanceBlocker(const FSpatialRay& Ray) noexcept
{
	constexpr double BlockerHeight = 0.3;
	if (Ray.Start.X == Ray.End.X && Ray.Start.Y == Ray.End.Y && std::abs(Ray.Start.Y) < 0.1
		&& Ray.Start.X < 0.0 && Ray.Start.X > -0.5 && Ray.Start.Z < BlockerHeight && Ray.End.Z > BlockerHeight)
	{
		return {{Ray.Start.X, Ray.Start.Y, BlockerHeight}, {0, 0, -1}, BlockerHeight - Ray.Start.Z, 11, 0, true};
	}
	return {};
}
}
