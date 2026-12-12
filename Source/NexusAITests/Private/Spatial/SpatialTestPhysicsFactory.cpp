#include "SpatialTestPhysicsFactory.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace Nexus::Spatial::Tests
{
class FSpatialTestPhysics final : public INexusSpatialPhysicsProvider
{
public:
	explicit FSpatialTestPhysics(FSpatialWorldProbe& InProbe) noexcept : Probe(InProbe) {}
	~FSpatialTestPhysics() override { Probe.bDestroyedWithPending |= Active.IsValid(); }

	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override;
	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override;
	void RequestCancel(FSpatialTicket Ticket) noexcept override;
	ESpatialStatus SetTileRevision(const FSpatialTileKey&, const FSpatialRevision*) noexcept override
	{
		++Probe.PhysicsRevisionUpdates;
		return ESpatialStatus::Ready;
	}
	void Pump() noexcept override;
	void BeginShutdown() noexcept override;

private:
	[[nodiscard]] static FSpatialRayHit TraceWall(const FSpatialRay& Ray) noexcept;

	FSpatialWorldProbe& Probe;
	std::array<FSpatialRay, FSpatialLimits::MaxRays> Rays;
	FSpatialTicket Active;
	std::size_t RayCount = 0;
	std::uint32_t SubmittedAt = 0;
	bool bIsCancelled = false;
	bool bIsDetached = false;
};

ESpatialStatus FSpatialTestPhysicsFactory::Create(UWorld&, RuntimeSupport::TShared<INexusSpatialPhysicsProvider>& Out) noexcept
{
	++Probe.PhysicsCreations;
	RuntimeSupport::TShared<FSpatialTestPhysics> Candidate = RuntimeSupport::TryMakeShared<FSpatialTestPhysics>(Probe);
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialTestPhysics::SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept
{
	if (bIsDetached || !Probe.FindSnapshot(Batch.Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Active.IsValid() || Batch.Rays.size() > Rays.size())
	{
		++Probe.CapacityRejections;
		return ESpatialStatus::Capacity;
	}
	if (Batch.Rays.empty())
	{
		return ESpatialStatus::Empty;
	}
	RayCount = Batch.Rays.size();
	std::copy(Batch.Rays.begin(), Batch.Rays.end(), Rays.begin());
	Active = {0, ++Probe.Submissions};
	SubmittedAt = Probe.Pumps;
	Out = Active;
	bIsCancelled = false;
	return ESpatialStatus::Pending;
}

FSpatialPoll FSpatialTestPhysics::PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept
{
	if (!Active.IsValid() || Ticket != Active)
	{
		return {ESpatialStatus::InvalidInput, 0};
	}
	if (!bIsDetached && (Probe.bHoldsResults || Probe.Pumps == SubmittedAt))
	{
		return {ESpatialStatus::Pending, 0};
	}
	if (bIsCancelled || bIsDetached)
	{
		++Probe.CancelledPolls;
		Active = {};
		return {ESpatialStatus::Cancelled, 0};
	}
	if (Results.size() < RayCount)
	{
		return {ESpatialStatus::Capacity, 0};
	}
	std::transform(Rays.begin(), Rays.begin() + RayCount, Results.begin(), &TraceWall);
	Active = {};
	return {ESpatialStatus::Ready, RayCount};
}

void FSpatialTestPhysics::RequestCancel(FSpatialTicket Ticket) noexcept
{
	if (Active.IsValid() && Ticket == Active && !bIsCancelled)
	{
		++Probe.Cancellations;
		bIsCancelled = true;
	}
}

void FSpatialTestPhysics::Pump() noexcept
{
	FSpatialWorldProbe& Observation = Probe;
	const std::uint32_t Shutdowns = Observation.Shutdowns;
	Observation.Pump();
	Observation.bDetachedInsidePump |= Observation.Shutdowns != Shutdowns;
}

void FSpatialTestPhysics::BeginShutdown() noexcept
{
	++Probe.Shutdowns;
	bIsDetached = true;
}

FSpatialRayHit FSpatialTestPhysics::TraceWall(const FSpatialRay& Ray) noexcept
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
	const double Distance = std::hypot(Point.X - Ray.Start.X, Point.Y - Ray.Start.Y, Point.Z - Ray.Start.Z);
	return {Point, {-1, 0, 0}, Distance, 17, 0, true};
}
}
