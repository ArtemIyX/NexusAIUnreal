#include "SpatialQueryServiceTest.h"
#include "Spatial/SpatialCoverGenerator.h"
#include <array>

namespace Nexus::Spatial::Tests
{
bool FSpatialQueryServiceTest::CheckPressure() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	FSpatialQueryServiceRequest Request{Scene.Input(), 1, 1, 1};
	Request.Query.Definition.Kind = ESpatialQueryKind::FindFiringPosition;
	const std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Request.Query.ExcludedCover = Excluded;
	FSpatialQueryResult Expected;
	if (Scene.Run(Request.Query, Expected) != ESpatialStatus::Ready || Expected.Count != 1
		|| Expected.Stats.RaysSubmitted < 2)
	{
		return false;
	}
	constexpr std::array<FSpatialRay, 1> BusyRay{{{{-1, 0, 1}, {1, 0, 1}}}};
	FSpatialTicket Busy;
	FSpatialQueryServiceTicket Ticket;
	if (Scene.Physics.SubmitRays({Scene.Initial, BusyRay}, Busy) != ESpatialStatus::Pending
		|| Service.Submit(Request, Ticket) != ESpatialStatus::Pending
		|| Service.Tick({1, 1, 12}) != ESpatialStatus::Ready || Service.GetTickStats().RaysDispatched != 0
		|| Service.Tick({0, 0, 1}) != ESpatialStatus::Ready || Service.GetTickStats().RaysDispatched != 0)
	{
		return false;
	}
	Scene.Physics.Finish();
	std::array<FSpatialRayHit, BusyRay.size()> Unused;
	if (Scene.Physics.PollRays(Busy, Unused).Status != ESpatialStatus::Ready)
	{
		return false;
	}
	FSpatialQueryResult Out;
	for (std::size_t Ray = 0; Ray < Expected.Stats.RaysSubmitted; ++Ray)
	{
		if (Service.Tick({0, 0, 1}) != ESpatialStatus::Ready || Service.GetTickStats().RaysDispatched != 1
			|| Service.Poll(Ticket, Out) != ESpatialStatus::Pending
			|| Service.Tick({}) != ESpatialStatus::Ready || Service.GetTickStats().PhysicsDrained != 0)
		{
			return false;
		}
		Scene.Physics.Finish();
	}
	return Service.Tick({}) == ESpatialStatus::Ready && Service.Poll(Ticket, Out) == ESpatialStatus::Ready && Out.Count == 1
		&& Out.Rows[0].Key == Expected.Rows[0].Key && Out.Rows[0].Pose == Expected.Rows[0].Pose
		&& Out.Rows[0].Score == Expected.Rows[0].Score && Out.Stats.Projections == Expected.Stats.Projections;
}

bool FSpatialQueryServiceTest::CheckSearchGrouping() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	Nav.MaxGoals = 1;
	FSpatialQueryServiceRequest A{Scene.Input(), 1, 1, 0};
	FSpatialQueryServiceRequest B{Scene.Input(), 2, 1, 0};
	FSpatialQueryServiceRequest C{Scene.Input(), 3, 1, 0};
	// An unrelated path-cost contract can still use the remaining search quota.
	++C.Query.Definition.MaxPathCost;
	const std::array<FSpatialCoverKey, 1> ExcludeNorth{Scene.North};
	const std::array<FSpatialCoverKey, 1> ExcludeSouth{Scene.South};
	A.Query.ExcludedCover = ExcludeNorth;
	B.Query.ExcludedCover = ExcludeSouth;
	C.Query.ExcludedCover = ExcludeSouth;
	FSpatialQueryServiceTicket First;
	FSpatialQueryServiceTicket Second;
	FSpatialQueryServiceTicket Third;
	if (Service.Submit(A, First) != ESpatialStatus::Pending || Service.Submit(B, Second) != ESpatialStatus::Pending
		|| Service.Submit(C, Third) != ESpatialStatus::Pending || Service.Tick({3, 2, 0}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats Shared = Service.GetTickStats();
	if (Nav.Calls != 2 || Shared.NavigationMembers != 3 || Shared.NavigationDestinations != 3 || Shared.NavigationDeferred != 2)
	{
		return false;
	}
	if (Service.Tick({0, 2, 3}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats Retried = Service.GetTickStats();
	if (Nav.Calls != 4 || Retried.NavigationSearches != 2 || Retried.NavigationMembers != 2
		|| Retried.NavigationDeferred != 0 || Retried.PhysicsMembers != 3 || Retried.PhysicsBatches != 1)
	{
		return false;
	}
	Scene.Physics.Finish();
	FSpatialQueryResult Out;
	return Service.Tick({}) == ESpatialStatus::Ready
		&& Service.Poll(First, Out) == ESpatialStatus::Ready && Out.Rows[0].Key.Point == Scene.South && Out.Stats.NavSearches == 2
		&& Service.Poll(Second, Out) == ESpatialStatus::Ready && Out.Rows[0].Key.Point == Scene.North && Out.Stats.NavSearches == 2
		&& Service.Poll(Third, Out) == ESpatialStatus::Ready && Out.Rows[0].Key.Point == Scene.North && Out.Stats.NavSearches == 1;
}

bool FSpatialQueryServiceTest::CheckDestinationFailure(ESpatialStatus Failure) noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	Nav.BadGoal = Scene.Cover->GetPoints()[0].Location;
	Nav.GoalFailure = Failure;
	const std::array<FSpatialCoverKey, 1> ExcludeNorth{Scene.North};
	const std::array<FSpatialCoverKey, 1> ExcludeSouth{Scene.South};
	FSpatialQueryServiceRequest Bad{Scene.Input(), 1, 1, 0};
	FSpatialQueryServiceRequest Good{Scene.Input(), 2, 1, 0};
	Bad.Query.ExcludedCover = ExcludeSouth;
	Good.Query.ExcludedCover = ExcludeNorth;
	FSpatialQueryServiceTicket BadTicket;
	FSpatialQueryServiceTicket GoodTicket;
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	if (Service.Submit(Bad, BadTicket) != ESpatialStatus::Pending || Service.Submit(Good, GoodTicket) != ESpatialStatus::Pending
		|| Service.Tick({2, 2, 0}) != ESpatialStatus::Ready || Nav.Calls != 1
		|| Service.GetTickStats().NavigationDeferred != 2 || Service.Poll(BadTicket, Out) != ESpatialStatus::Pending
		|| Service.Poll(GoodTicket, Out) != ESpatialStatus::Pending)
	{
		return false;
	}
	if (Service.Tick({0, 2, 1}) != ESpatialStatus::Ready || Nav.Calls != 3
		|| Service.Poll(BadTicket, Out) != Failure || Out.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Scene.Physics.Finish();
	return Service.Tick({}) == ESpatialStatus::Ready && Service.Poll(GoodTicket, Out) == ESpatialStatus::Ready
		&& Out.Count == 1 && Out.Rows[0].Key.Point == Scene.South && Out.Stats.NavSearches == 2;
}

class FSpatialQueryDenseFixture
{
public:
	[[nodiscard]] static bool Build(FSpatialQueryTestScene& Scene, FSpatialCoverLease& Cover) noexcept
	{
		constexpr std::array<FSpatialBoundary, 1> Bounds{{
			{17, 2, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
		FSpatialCoverSettings Settings;
		Settings.Spacing = 0.05;
		Settings.MergeDistance = 0.0;
		FSpatialCoverGenerator Job;
		if (Scene.Nav.Publish(Scene.Initial, Bounds) != ESpatialStatus::Ready || Job.Prepare(Settings) != ESpatialStatus::Ready
			|| Job.Begin(Scene.Nav, Scene.Physics, Scene.Initial) != ESpatialStatus::Pending)
		{
			return false;
		}
		for (std::size_t Step = 0; Step <= FSpatialCoverLimits::MaxSamples; ++Step)
		{
			const ESpatialStatus Status = Job.Advance(Scene.Initial, Cover);
			if (Status != ESpatialStatus::Pending)
			{
				return Status == ESpatialStatus::Ready && Cover && Cover->GetPoints().size() > 16;
			}
			Scene.Physics.Finish();
		}
		return false;
	}
};

bool FSpatialQueryServiceTest::CheckDestinationLimit() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	FSpatialCoverLease Dense;
	if (!Start(Scene, Nav, Service) || !FSpatialQueryDenseFixture::Build(Scene, Dense))
	{
		return false;
	}
	FSpatialQueryServiceRequest Request{Scene.Input(), 1, 1, 0};
	Request.Query.Origin = {{-2.0, 0, 0}, 2};
	Request.Query.Cover = Dense;
	Request.Query.Definition.MinCoverage = 0.0;
	FSpatialQueryServiceTicket Ticket;
	if (Service.Submit(Request, Ticket) != ESpatialStatus::Pending)
	{
		return false;
	}
	Request.Query.Cover.reset();
	Request.Query.Definition.bAllowsNavFallback = true;
	for (std::size_t Slot = 1; Slot < FSpatialQueryServiceLimits::MaxSlots; ++Slot)
	{
		++Request.Requester;
		Request.Query.Definition.Radius = 0.25 + 0.025 * static_cast<double>(Slot);
		if (Service.Submit(Request, Ticket) != ESpatialStatus::Pending)
		{
			return false;
		}
	}
	constexpr std::size_t Budget = FSpatialQueryServiceLimits::MaxSlots;
	if (Service.Tick({Budget, Budget, 0}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats First = Service.GetTickStats();
	if (First.NavigationSearches != 1 || First.NavigationDeferred == 0
		|| First.NavigationDestinations > FSpatialLimits::MaxDestinations
		|| First.NavigationMembers + First.NavigationDeferred != Budget)
	{
		return false;
	}
	if (Service.Tick({0, Budget, 0}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats Second = Service.GetTickStats();
	Service.BeginShutdown();
	return Second.NavigationSearches == 1 && Second.NavigationMembers == First.NavigationDeferred
		&& Second.NavigationDeferred == 0 && Service.Tick({}) == ESpatialStatus::Ready && Service.IsDrained();
}

bool FSpatialQueryServiceTest::CheckSlotLimit() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	std::array<FSpatialQueryServiceTicket, FSpatialQueryServiceLimits::MaxSlots> Tickets;
	for (std::size_t Slot = 0; Slot < Tickets.size(); ++Slot)
	{
		if (!Add(Service, Scene, Slot + 1, Tickets[Slot]))
		{
			return false;
		}
	}
	const FSpatialQueryServiceTicket Sentinel{4, 7};
	FSpatialQueryServiceTicket Rejected = Sentinel;
	if (Service.Submit({Scene.Input(), 999, 1, 0}, Rejected) != ESpatialStatus::Capacity || Rejected != Sentinel
		|| Service.Submit({Scene.Input(), 1, 1, 0}, Rejected) != ESpatialStatus::InvalidInput || Rejected != Sentinel
		|| Service.Tick({FSpatialQueryServiceLimits::MaxSlots + 1, 0, 0}) != ESpatialStatus::InvalidInput)
	{
		return false;
	}
	Service.BeginShutdown();
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	if (Service.Tick({}) != ESpatialStatus::Ready || !Service.IsDrained())
	{
		return false;
	}
	for (FSpatialQueryServiceTicket Ticket : Tickets)
	{
		if (Service.Poll(Ticket, Out) != ESpatialStatus::Cancelled || Out.DefinitionId != Scene.ResultSentinel)
		{
			return false;
		}
	}
	return true;
}
}
