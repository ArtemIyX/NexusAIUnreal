#include "SpatialQueryServiceTest.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include <array>

namespace Nexus::Spatial::Tests
{
bool FSpatialQueryServiceTest::CheckPathContexts() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	constexpr FSpatialExposureGrid Grid{-4, -4, 8, 1, 1};
	constexpr std::array<FSpatialExposureCell, 1> Samples{{{0.25F, true}}};
	FSpatialExposureLease Exposure;
	FSpatialExposureLease Separate;
	if (FSpatialExposureRaster::Build(Scene.Initial, Grid, Samples, Exposure) != ESpatialStatus::Ready
		|| FSpatialExposureRaster::Build(Scene.Initial, Grid, Samples, Separate) != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryServiceRequest Request{Scene.Input(), 1, 1, 1};
	Request.Query.Path.Exposure = Exposure;
	const std::size_t Before = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
	std::array<FSpatialQueryServiceTicket, 4> Tickets;
	for (std::size_t Index = 0; Index < Tickets.size(); ++Index)
	{
		Request.Requester = Index + 1;
		if (Index == 2)
		{
			Request.Query.Path.Profile = FSpatialPathProfile::MinExposure(2.0F);
		}
		if (Index == 3)
		{
			Request.Query.Path.Profile = {};
			Request.Query.Path.Exposure = Separate;
		}
		if (Service.Submit(Request, Tickets[Index]) != ESpatialStatus::Pending)
		{
			return false;
		}
	}
	Request.Query.Path = {};
	Exposure.reset();
	Separate.reset();
	if (Service.Tick({4, 1, 0}) != ESpatialStatus::Ready || Nav.Calls != 1
		|| Service.GetTickStats().NavigationMembers != 2 || Service.GetTickStats().NavigationDeferred != 2)
	{
		return false;
	}
	if (Service.Tick({0, 2, 0}) != ESpatialStatus::Ready || Nav.Calls != 3
		|| Service.GetTickStats().NavigationMembers != 2 || Service.GetTickStats().NavigationDeferred != 0)
	{
		return false;
	}
	for (FSpatialQueryServiceTicket Ticket : Tickets)
	{
		if (Service.RequestCancel(Ticket) != ESpatialStatus::Ready)
		{
			return false;
		}
	}
	if (Service.Tick({}) != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryResult Out;
	for (FSpatialQueryServiceTicket Ticket : Tickets)
	{
		if (Service.Poll(Ticket, Out) != ESpatialStatus::Cancelled)
		{
			return false;
		}
	}
	return Service.IsDrained() && RuntimeSupport::FFallibleAllocation::AllocationAttempts() == Before;
}
}
