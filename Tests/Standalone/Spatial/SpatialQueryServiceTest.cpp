#include "SpatialQueryServiceTest.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cstdio>

namespace Nexus::Spatial::Tests
{
bool FSpatialQueryServiceTest::Start(FSpatialQueryTestScene& Scene, FSpatialQueryServiceTestNav& Nav,
	FSpatialQueryService& Service) noexcept
{
	return Scene.Build() && Service.Prepare(Nav, Scene.Physics) == ESpatialStatus::Ready
		&& Service.SetTileRevision(Scene.Initial.Key, &Scene.Initial) == ESpatialStatus::Ready;
}

bool FSpatialQueryServiceTest::Add(FSpatialQueryService& Service, const FSpatialQueryTestScene& Scene,
	std::uint64_t Requester, FSpatialQueryServiceTicket& Out) noexcept
{
	return Service.Submit({Scene.Input(), Requester, 1, 0}, Out) == ESpatialStatus::Pending;
}

bool FSpatialQueryServiceTest::CheckAdmissionAndReuse() noexcept
{
	FSpatialQueryTestScene Scene;
	if (!Scene.Build())
	{
		return false;
	}
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	for (std::size_t Failure = 0; Failure <= FSpatialQueryServiceLimits::MaxSlots; ++Failure)
	{
		const RuntimeSupport::FAllocationFailureScope Fault(Failure);
		if (Service.Prepare(Nav, Scene.Physics) != ESpatialStatus::AllocationFailure || !Service.IsDrained())
		{
			return false;
		}
	}
	if (Service.Prepare(Nav, Scene.Physics) != ESpatialStatus::Ready
		|| Service.SetTileRevision(Scene.Initial.Key, &Scene.Initial) != ESpatialStatus::Ready)
	{
		return false;
	}
	using FCppAllocation = Attention::Tests::FAttentionAllocationProbe;
	using FRuntimeAllocation = RuntimeSupport::FFallibleAllocation;
	const std::size_t BeforeCpp = FCppAllocation::GetCount();
	const std::size_t BeforeRuntime = FRuntimeAllocation::AllocationAttempts();
	FSpatialQueryServiceRequest Request{Scene.Input(), 20, 2, 7};
	FSpatialQueryServiceTicket SecondSequence;
	FSpatialQueryServiceTicket FirstSequence;
	FSpatialQueryServiceTicket SmallerRequester;
	FSpatialQueryServiceTicket HighPriority;
	if (Service.Submit(Request, SecondSequence) != ESpatialStatus::Pending)
	{
		return false;
	}
	Request.Sequence = 1;
	if (Service.Submit(Request, FirstSequence) != ESpatialStatus::Pending)
	{
		return false;
	}
	Request.Requester = 10;
	if (Service.Submit(Request, SmallerRequester) != ESpatialStatus::Pending)
	{
		return false;
	}
	Request.Requester = 30;
	++Request.Priority;
	if (Service.Submit(Request, HighPriority) != ESpatialStatus::Pending)
	{
		return false;
	}
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	const std::array<FSpatialQueryServiceTicket, 4> InOrder{HighPriority, SmallerRequester, FirstSequence, SecondSequence};
	for (FSpatialQueryServiceTicket Ticket : InOrder)
	{
		if (Service.Tick({1, 0, 0}) != ESpatialStatus::Ready || Service.GetTickStats().Admissions != 1
			|| Service.GetTickStats().NavigationSearches != 0
			|| Service.Tick({0, 1, 1}) != ESpatialStatus::Ready || Service.GetTickStats().NavigationSearches != 1
			|| Service.GetTickStats().RaysDispatched != 1 || Service.Poll(Ticket, Out) != ESpatialStatus::Pending)
		{
			return false;
		}
		Scene.Physics.Finish();
		if (Service.Tick({}) != ESpatialStatus::Ready || Service.GetTickStats().PhysicsDrained != 1
			|| Service.Poll(Ticket, Out) != ESpatialStatus::Ready || Out.GetRows().size() != 1
			|| Out.Rows[0].Key.Point != Scene.South)
		{
			return false;
		}
	}
	FSpatialQueryServiceTicket Reused;
	return Add(Service, Scene, 99, Reused) && Reused.Slot == SecondSequence.Slot && Reused.Generation != SecondSequence.Generation
		&& Service.Poll(SecondSequence, Out) == ESpatialStatus::InvalidInput
		&& Service.RequestCancel(Reused) == ESpatialStatus::Ready && Service.Tick({}) == ESpatialStatus::Ready
		&& Service.Poll(Reused, Out) == ESpatialStatus::Cancelled && Out.Rows[0].Key.Point == Scene.South
		&& Service.IsDrained() && FCppAllocation::GetCount() == BeforeCpp
		&& FRuntimeAllocation::AllocationAttempts() == BeforeRuntime;
}

bool FSpatialQueryServiceTest::CheckSharedCancellation() noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	if (!Start(Scene, Nav, Service))
	{
		return false;
	}
	FSpatialQueryServiceTicket NorthOnly;
	FSpatialQueryServiceTicket Whole;
	FSpatialQueryServiceRequest Narrow{Scene.Input(), 1, 1, 1};
	std::array<FSpatialCoverKey, 1> Excluded{Scene.South};
	Narrow.Query.ExcludedCover = Excluded;
	if (Service.Submit(Narrow, NorthOnly) != ESpatialStatus::Pending || !Add(Service, Scene, 2, Whole))
	{
		return false;
	}
	Excluded[0] = Scene.North;
	Narrow.Query.Cover.reset();
	const std::size_t Submissions = Scene.Physics.GetSubmissionCount();
	if (Service.Tick({2, 1, 2}) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialQueryServiceStats Stats = Service.GetTickStats();
	if (Nav.Calls != 1 || Nav.LastDestinations != 2 || Stats.NavigationMembers != 2 || Stats.NavigationDestinations != 2
		|| Stats.PhysicsBatches != 1 || Stats.PhysicsMembers != 2 || Stats.RaysDispatched != 2
		|| Scene.Physics.GetSubmissionCount() != Submissions + 1)
	{
		return false;
	}
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	if (Service.RequestCancel(NorthOnly) != ESpatialStatus::Ready || Service.Tick({}) != ESpatialStatus::Ready
		|| Scene.Physics.GetCancelCount() != 0 || Service.Poll(NorthOnly, Out) != ESpatialStatus::Pending
		|| Out.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Scene.Physics.Finish();
	return Service.Tick({}) == ESpatialStatus::Ready && Service.GetTickStats().PhysicsDrained == 1
		&& Service.Poll(NorthOnly, Out) == ESpatialStatus::Cancelled && Out.DefinitionId == Scene.ResultSentinel
		&& Service.Poll(Whole, Out) == ESpatialStatus::Ready && Out.Count == 1 && Out.Rows[0].Key.Point == Scene.South
		&& Service.IsDrained();
}

bool FSpatialQueryServiceTest::CheckAllRetired(bool bUseStale) noexcept
{
	FSpatialQueryTestScene Scene;
	FSpatialQueryServiceTestNav Nav(Scene.Nav);
	FSpatialQueryService Service;
	FSpatialQueryServiceTicket First;
	FSpatialQueryServiceTicket Second;
	if (!Start(Scene, Nav, Service) || !Add(Service, Scene, 1, First) || !Add(Service, Scene, 2, Second)
		|| Service.Tick({2, 1, 2}) != ESpatialStatus::Ready || Service.GetTickStats().PhysicsMembers != 2)
	{
		return false;
	}
	if (bUseStale)
	{
		if (Service.SetTileRevision(Scene.Initial.Key, &Scene.Updated) != ESpatialStatus::Ready)
		{
			return false;
		}
	}
	else
	{
		Service.BeginShutdown();
	}
	FSpatialQueryResult Out;
	Out.DefinitionId = Scene.ResultSentinel;
	if (Service.Tick({}) != ESpatialStatus::Ready || Service.IsDrained() || Scene.Physics.GetCancelCount() != 1
		|| Service.Tick({}) != ESpatialStatus::Ready || Scene.Physics.GetCancelCount() != 1
		|| Service.Poll(First, Out) != ESpatialStatus::Pending || Out.DefinitionId != Scene.ResultSentinel)
	{
		return false;
	}
	Scene.Physics.Finish();
	const ESpatialStatus Expected = bUseStale ? ESpatialStatus::StaleRevision : ESpatialStatus::Cancelled;
	FSpatialQueryServiceTicket Sentinel{4, 7};
	const ESpatialStatus SubmitStatus = bUseStale ? ESpatialStatus::StaleRevision : ESpatialStatus::Unavailable;
	return Service.Tick({}) == ESpatialStatus::Ready && Service.IsDrained()
		&& Service.Poll(First, Out) == Expected && Service.Poll(Second, Out) == Expected && Out.DefinitionId == Scene.ResultSentinel
		&& Service.Submit({Scene.Input(), 3, 1, 0}, Sentinel) == SubmitStatus && Sentinel == FSpatialQueryServiceTicket{4, 7};
}
}

int main()
{
	using FTest = Nexus::Spatial::Tests::FSpatialQueryServiceTest;
	if (!FTest::CheckAdmissionAndReuse())
	{
		std::fputs("Spatial service admission, allocation or ticket reuse failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckSharedCancellation() || !FTest::CheckAllRetired(false) || !FTest::CheckAllRetired(true))
	{
		std::fputs("Spatial service shared cancellation or stale drain failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckPressure())
	{
		std::fputs("Spatial service backpressure failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckSearchGrouping())
	{
		std::fputs("Spatial service navigation group retry failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckPathContexts())
	{
		std::fputs("Spatial service path profile batching or lease retention failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckOverwatchAdmission() || !FTest::CheckOverwatchGrouping())
	{
		std::fputs("Overwatch service admission, retained context, or shared navigation failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckOverwatchBudget() || !FTest::CheckOverwatchDrain(false) || !FTest::CheckOverwatchDrain(true))
	{
		std::fputs("Overwatch service allowance or terminal drain failed.\n", stderr);
		return 1;
	}
	if (!FTest::CheckDispatchOrder())
	{
		std::fputs("Spatial service mixed-revision dispatch order failed.\n", stderr);
		return 1;
	}
	using Nexus::Spatial::ESpatialStatus;
	constexpr std::array DestinationFailures{ESpatialStatus::StaleRevision, ESpatialStatus::Capacity,
		ESpatialStatus::InvalidInput, ESpatialStatus::Failed};
	for (ESpatialStatus Failure : DestinationFailures)
	{
		if (!FTest::CheckDestinationFailure(Failure))
		{
			std::fprintf(stderr, "Spatial service destination retry failed for status %d.\n", static_cast<int>(Failure));
			return 1;
		}
	}
	if (!FTest::CheckDestinationLimit() || !FTest::CheckSlotLimit())
	{
		std::fputs("Spatial service destination or slot limit failed.\n", stderr);
		return 1;
	}
	return 0;
}
