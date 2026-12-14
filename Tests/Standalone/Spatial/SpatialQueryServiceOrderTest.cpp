#include "SpatialQueryServiceTest.h"
#include <array>

namespace Nexus::Spatial::Tests
{
struct FSpatialDispatchAttempt
{
	FSpatialRevision Revision;
	std::size_t Rays = 0;
};

class FSpatialOrderProbe final : public IPhysicsQuery
{
public:
	explicit FSpatialOrderProbe(FSpatialFakePhysics& InPort) noexcept : Port(InPort) {}

	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override
	{
		if (Attempts < Records.size())
		{
			Records[Attempts] = {Batch.Revision, Batch.Rays.size()};
		}
		++Attempts;
		if (bBlocksDispatch)
		{
			return ESpatialStatus::Capacity;
		}
		if (!Port.GetRetainedRevision().IsValid())
		{
			Port.Publish(Batch.Revision);
		}
		return Port.SubmitRays(Batch, Out);
	}

	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override
	{
		return Port.PollRays(Ticket, Results);
	}

	void RequestCancel(FSpatialTicket Ticket) noexcept override
	{
		Port.RequestCancel(Ticket);
	}

	FSpatialFakePhysics& Port;
	std::array<FSpatialDispatchAttempt, 4> Records;
	std::size_t Attempts = 0;
	bool bBlocksDispatch = true;
};

bool FSpatialQueryServiceTest::CheckDispatchOrder() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialOrderProbe Physics(Scene.Physics);
	FSpatialQueryService Service;
	constexpr FSpatialRevision Other{{1, 10}, 1, 1, 1};
	if (!Scene.Build() || FSpatialNavSnapshot::Create(Other, {}, Nav.Alternate) != ESpatialStatus::Ready
		|| Service.Prepare(Nav, Physics) != ESpatialStatus::Ready
		|| Service.SetTileRevision(Scene.Initial.Key, &Scene.Initial) != ESpatialStatus::Ready
		|| Service.SetTileRevision(Other.Key, &Other) != ESpatialStatus::Ready)
	{
		return false;
	}
	Nav.Canonical = Scene.Initial;
	FSpatialQueryServiceRequest Request{Scene.Input(), 1, 1, 1};
	Request.Query.Cover.reset();
	Request.Query.Definition.bAllowsNavFallback = true;
	Request.Query.Origin = {{-2, 0, 0}, 2};
	FSpatialQueryServiceTicket Low;
	if (Service.Submit(Request, Low) != ESpatialStatus::Pending || Service.Tick({1, 1, 1}) != ESpatialStatus::Ready
		|| Physics.Attempts != 1 || Physics.Records[0].Revision != Scene.Initial || Service.GetTickStats().PhysicsBatches != 0)
	{
		return false;
	}
	FSpatialQueryServiceTicket Middle;
	FSpatialQueryServiceTicket High;
	++Request.Requester;
	++Request.Priority;
	Request.Query.Revision = Other;
	Request.Query.Navigation = Nav.Alternate;
	if (Service.Submit(Request, Middle) != ESpatialStatus::Pending)
	{
		return false;
	}
	++Request.Requester;
	++Request.Priority;
	Request.Query.Revision = Scene.Initial;
	Request.Query.Navigation = Scene.Navigation;
	Request.Query.Cover = Scene.Cover;
	Physics.bBlocksDispatch = false;
	if (Service.Submit(Request, High) != ESpatialStatus::Pending || Service.Tick({2, 2, 2}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats Stats = Service.GetTickStats();
	if (Physics.Attempts != 3 || Stats.RaysDispatched != 1 || Stats.PhysicsMembers != 1
		|| Physics.Records[1].Revision != Scene.Initial || Physics.Records[1].Rays != 1
		|| Physics.Records[2].Revision != Other || Physics.Records[2].Rays != 1)
	{
		return false;
	}
	Service.BeginShutdown();
	if (Service.Tick({}) != ESpatialStatus::Ready || Service.IsDrained())
	{
		return false;
	}
	Scene.Physics.Finish();
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	return Service.Tick({}) == ESpatialStatus::Ready && Service.IsDrained()
		&& Service.Poll(High, Out) == ESpatialStatus::Cancelled && Service.Poll(Middle, Out) == ESpatialStatus::Cancelled
		&& Service.Poll(Low, Out) == ESpatialStatus::Cancelled && Out.DefinitionId == Scene.ResultSentinel;
}
}
