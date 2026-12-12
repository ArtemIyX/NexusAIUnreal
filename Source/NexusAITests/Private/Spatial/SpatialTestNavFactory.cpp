#include "SpatialTestNavFactory.h"
#include <cmath>

namespace Nexus::Spatial::Tests
{
class FSpatialTestNav final : public INavQuery
{
public:
	explicit FSpatialTestNav(FSpatialWorldProbe& InProbe) noexcept : Probe(InProbe) {}
	ESpatialStatus AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept override;
	ESpatialStatus Project(const FSpatialRevision& Revision, const FSpatialProjection& Request,
		FSpatialNavLocation& Out) noexcept override;
	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Results) noexcept override;

private:
	FSpatialWorldProbe& Probe;
};

ESpatialStatus FSpatialTestNavFactory::Create(UWorld&, RuntimeSupport::TShared<INavQuery>& Out) noexcept
{
	if (Probe.OnNavCreate)
	{
		Probe.OnNavCreate(Probe.CallbackContext);
	}
	RuntimeSupport::TShared<FSpatialTestNav> Candidate = RuntimeSupport::TryMakeShared<FSpatialTestNav>(Probe);
	if (!Candidate)
	{
		return ESpatialStatus::AllocationFailure;
	}
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialTestNav::AcquireTile(const FSpatialRevision& Revision, FSpatialNavLease& Out) noexcept
{
	if (Probe.Admissions < Probe.AdmissionOrder.size())
	{
		Probe.AdmissionOrder[Probe.Admissions] = Revision;
	}
	++Probe.Admissions;
	const FSpatialNavLease* Snapshot = Probe.FindSnapshot(Revision);
	if (!Snapshot)
	{
		return ESpatialStatus::Unavailable;
	}
	Out = *Snapshot;
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialTestNav::Project(const FSpatialRevision& Revision, const FSpatialProjection& Request,
	FSpatialNavLocation& Out) noexcept
{
	++Probe.Projections;
	if (!Probe.FindSnapshot(Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Probe.OnProject)
	{
		Probe.OnProject(Probe.CallbackContext);
	}
	if (Probe.bRejectsProjection)
	{
		return ESpatialStatus::Empty;
	}
	Out = {Request.Position, 1};
	return ESpatialStatus::Ready;
}

ESpatialStatus FSpatialTestNav::TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
	std::span<FSpatialPathResult> Results) noexcept
{
	if (!Probe.FindSnapshot(Revision))
	{
		return ESpatialStatus::StaleRevision;
	}
	const ESpatialStatus Valid = Request.Validate(Results.size());
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	for (std::size_t Index = 0; Index < Request.Destinations.size(); ++Index)
	{
		const FSpatialPoint& Start = Request.Origin.Position;
		const FSpatialNavLocation& Goal = Request.Destinations[Index];
		const double Cost = std::hypot(Start.X - Goal.Position.X, Start.Y - Goal.Position.Y, Start.Z - Goal.Position.Z);
		const bool bIsReachable = Request.Origin.Polygon == Goal.Polygon && Cost <= Request.MaxCost;
		Results[Index] = {bIsReachable ? Cost : 0.0, bIsReachable};
	}
	return ESpatialStatus::Ready;
}
}
