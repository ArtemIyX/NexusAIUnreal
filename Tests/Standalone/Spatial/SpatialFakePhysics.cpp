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
	Retained = {};
	return {ESpatialStatus::Ready, Count};
}

void FSpatialFakePhysics::RequestCancel(FSpatialTicket Ticket) noexcept
{
	if (Owns(Ticket))
	{
		bIsCancelled = true;
	}
}

bool FSpatialFakePhysics::Owns(FSpatialTicket Ticket) const noexcept
{
	return Retained.IsValid() && Ticket.IsValid() && Ticket.Slot == 0 && Ticket.Generation == Generation;
}

FSpatialRayHit FSpatialFakePhysics::Probe(const FSpatialRay& Ray) noexcept
{
	if (Ray.Start.X >= 0.0 || Ray.End.X < 0.0)
	{
		return {};
	}
	const double T = -Ray.Start.X / (Ray.End.X - Ray.Start.X);
	const FSpatialPoint Point{0.0, std::lerp(Ray.Start.Y, Ray.End.Y, T), std::lerp(Ray.Start.Z, Ray.End.Z, T)};
	if (std::abs(Point.Y) > 1.0 || Point.Z < 0.0 || Point.Z > 2.0)
	{
		return {};
	}
	return {Point, {-1, 0, 0}, std::hypot(Point.X - Ray.Start.X, Point.Y - Ray.Start.Y, Point.Z - Ray.Start.Z), 7, 3, true};
}
}
