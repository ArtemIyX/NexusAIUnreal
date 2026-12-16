#include "Spatial/INavQuery.h"
#include "Spatial/IPhysicsQuery.h"
#include "Spatial/SpatialProgramProviders.h"

#if !defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST)
#include "Misc/AutomationTest.h"
#endif

namespace Nexus::Spatial::Tests
{
namespace
{
constexpr FSpatialRevision Revision{{1, 2}, 3, 4, 5};
constexpr FSpatialPoint Candidate{1.0, 2.0, 3.0};
constexpr FSpatialPoint Context{5.0, 2.0, 3.0};

class FProgramNav final : public INavQuery
{
public:
	ESpatialStatus AcquireTile(const FSpatialRevision&, FSpatialNavLease&) noexcept override
	{
		return ESpatialStatus::Unavailable;
	}

	ESpatialStatus Project(const FSpatialRevision& Current, const FSpatialProjection& Request,
		FSpatialNavLocation& Out) noexcept override
	{
		if (Current != Revision)
		{
			return ESpatialStatus::StaleRevision;
		}
		LastProjection = Request;
		++ProjectionCount;
		if (ProjectionStatus == ESpatialStatus::Ready)
		{
			Out = {{Request.Position.X, Request.Position.Y, 0.0}, 12};
		}
		return ProjectionStatus;
	}

	ESpatialStatus TestReachability(const FSpatialRevision& Current, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Results) noexcept override
	{
		const FSpatialPoint ProjectedOrigin{Context.X, Context.Y, 0.0};
		const FSpatialPoint ProjectedCandidate{Candidate.X, Candidate.Y, 0.0};
		if (Current != Revision || Request.Origin.Position != ProjectedOrigin || Request.Origin.Polygon != 12
			|| Request.Destinations.size() != 1 || Request.Destinations[0].Position != ProjectedCandidate
			|| Request.Destinations[0].Polygon != 12 || Request.MaxCost != 50.0 || Request.MaxSearchNodes != 23
			|| Results.size() != 1)
		{
			return ESpatialStatus::Failed;
		}
		if (PathStatus == ESpatialStatus::Ready)
		{
			Results[0] = {11.0, bReachable, 7.0};
		}
		return PathStatus;
	}

	FSpatialProjection LastProjection;
	std::size_t ProjectionCount = 0;
	ESpatialStatus ProjectionStatus = ESpatialStatus::Ready;
	ESpatialStatus PathStatus = ESpatialStatus::Ready;
	bool bReachable = true;
};

class FProgramPhysics final : public IPhysicsQuery
{
public:
	ESpatialStatus SubmitRays(const FSpatialRayBatch& Batch, FSpatialTicket& Out) noexcept override
	{
		if (bActive || Batch.Revision != Revision || Batch.Rays.size() != 1
			|| Batch.Rays[0].Start != Candidate || Batch.Rays[0].End != Context)
		{
			return ESpatialStatus::Failed;
		}

		bActive = true;
		Out = {0, ++Generation};
		return ESpatialStatus::Pending;
	}

	FSpatialPoll PollRays(FSpatialTicket Ticket, std::span<FSpatialRayHit> Results) noexcept override
	{
		++PollCount;
		if (!bActive || Ticket != FSpatialTicket{0, Generation} || Results.size() != 1)
		{
			return {ESpatialStatus::InvalidInput, 0};
		}
		if (NextPoll == ESpatialStatus::Pending || NextPoll == ESpatialStatus::Capacity)
		{
			return {NextPoll, 0};
		}
		bActive = false;
		if (NextPoll == ESpatialStatus::Ready)
		{
			Results[0].bIsBlocking = bBlocking;
			return {ESpatialStatus::Ready, 1};
		}
		return {NextPoll, 0};
	}

	void RequestCancel(FSpatialTicket Ticket) noexcept override
	{
		if (bActive && Ticket == FSpatialTicket{0, Generation})
		{
			++CancelCount;
		}
	}

	ESpatialStatus NextPoll = ESpatialStatus::Pending;
	std::uint32_t Generation = 0;
	std::size_t PollCount = 0;
	std::size_t CancelCount = 0;
	bool bActive = false;
	bool bBlocking = true;
};

FSpatialProgramWork MakeWork(ESpatialProgramOp Op) noexcept
{
	FSpatialProgramWork Work;
	Work.Op = Op;
	Work.Revision = Revision;
	Work.Origin = {9.0, 8.0, 7.0};
	Work.Candidate = Candidate;
	Work.Context = Context;
	return Work;
}

bool TestNavigation() noexcept
{
	FProgramNav Nav;
	FSpatialProgramProvider Provider(&Nav, nullptr, {}, 2.0, 50.0);
	auto Work = MakeWork(ESpatialProgramOp::Project);
	Work.A = 3.0;
	std::uint64_t Ticket = 51;
	FSpatialProgramWorkResult Out;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Ready || !Out.bAvailable
		|| Out.Point != FSpatialPoint{Candidate.X, Candidate.Y, 0.0} || Ticket != 51
		|| Nav.ProjectionCount != 1 || Nav.LastProjection.MaxDistance != 3.0)
	{
		return false;
	}

	Work.Op = ESpatialProgramOp::MeasurePathDistance;
	Work.SearchNodeLimit = 23;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Ready || !Out.bAvailable
		|| Out.Value != 7.0 || Out.SearchNodesUsed != 23 || Nav.LastProjection.MaxDistance != 2.0)
	{
		return false;
	}
	Nav.bReachable = false;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Ready || Out.bAvailable || Out.SearchNodesUsed != 23)
	{
		return false;
	}
	Nav.ProjectionStatus = ESpatialStatus::Empty;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Ready || Out.bAvailable || Out.SearchNodesUsed != 0)
	{
		return false;
	}

	Nav.ProjectionStatus = ESpatialStatus::Ready;
	Nav.PathStatus = ESpatialStatus::SearchBudgetExhausted;
	Out.Value = 42.0;
	return Provider.Begin(Work, Ticket, Out) == ESpatialStatus::SearchBudgetExhausted && Out.Value == 42.0;
}

bool TestVisibility() noexcept
{
	FProgramPhysics Physics;
	FSpatialProgramProvider Provider(nullptr, &Physics);
	auto Work = MakeWork(ESpatialProgramOp::MeasureVisibility);
	FSpatialProgramWorkResult Out;
	Out.Value = 42.0;
	std::uint64_t Ticket = 0;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Pending)
	{
		return false;
	}

	std::uint64_t Unused = 0;
	const bool bBusy = Provider.Begin(Work, Unused, Out) == ESpatialStatus::Busy && Unused == 0;
	const bool bWrongTicketIgnored = Provider.Poll(Ticket + 1, Out) == ESpatialStatus::InvalidInput && Physics.PollCount == 0;
	Physics.NextPoll = ESpatialStatus::Capacity;
	const bool bRetry = Provider.Poll(Ticket, Out) == ESpatialStatus::Pending && Out.Value == 42.0;
	Physics.NextPoll = ESpatialStatus::Ready;
	const bool bBlocked = Provider.Poll(Ticket, Out) == ESpatialStatus::Ready && Out.Value == 0.0 && Out.bAvailable;

	const std::uint64_t Initial = Ticket;
	if (Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Pending)
	{
		return false;
	}
	Provider.RequestCancel(Ticket);
	Provider.RequestCancel(Ticket);
	Physics.NextPoll = ESpatialStatus::Pending;
	const bool bWaitingForDrain = Provider.Poll(Ticket, Out) == ESpatialStatus::Pending
		&& Physics.bActive && Physics.CancelCount == 1;
	Physics.NextPoll = ESpatialStatus::Ready;
	Physics.bBlocking = false;
	const bool bCancelled = Provider.Poll(Ticket, Out) == ESpatialStatus::Cancelled && Out.Value == 0.0 && !Physics.bActive;

	Work.Context = Work.Candidate;
	const bool bSamePointVisible = Provider.Begin(Work, Unused, Out) == ESpatialStatus::Ready && Out.Value == 1.0;
	return Ticket > Initial && bBusy && bWrongTicketIgnored && bRetry && bBlocked && bWaitingForDrain && bCancelled && bSamePointVisible;
}

ESpatialStatus EvaluateExtension(const void* UserData, const FSpatialProgramWork& Work, double& Out) noexcept
{
	if (Work.Context != Context || Work.Candidate != Candidate || Work.Revision != Revision)
	{
		return ESpatialStatus::InvalidInput;
	}
	Out = *static_cast<const double*>(UserData) + Work.A;
	return ESpatialStatus::Ready;
}

bool TestExtension() noexcept
{
	constexpr std::uint32_t Id = 17;
	constexpr std::uint16_t Version = 2;
	const double Bias = 5.0;
	const FSpatialProgramMeasurementExtension Extension{Id, Version, &EvaluateExtension, &Bias};
	FSpatialProgramProvider Provider(nullptr, nullptr, {}, 1.0, 50.0, {&Extension, 1});
	FSpatialProgramWork Work = MakeWork(ESpatialProgramOp::MeasureCustom);
	Work.ExtensionId = Id;
	Work.ExtensionVersion = Version;
	Work.A = 3.0;
	FSpatialProgramWorkResult Out;
	std::uint64_t Ticket = 42;
	if (!Provider.Supports(Work.Op, Id, Version) || Provider.Supports(Work.Op, Id, Version + 1)
		|| Provider.Supports(Work.Op, Id + 1, Version)
		|| Provider.Begin(Work, Ticket, Out) != ESpatialStatus::Ready || Out.Value != 8.0 || Ticket != 42)
	{
		return false;
	}
	Work.ExtensionVersion = Version + 1;
	return Provider.Begin(Work, Ticket, Out) == ESpatialStatus::Unavailable && Out.Value == 8.0;
}
}

#if defined(NEXUS_SPATIAL_PROGRAM_PORTABLE_TEST)
bool RunSpatialProgramProviderTests() noexcept
{
	return TestNavigation() && TestVisibility() && TestExtension();
}
#elif WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialProgramProvidersTest, "NexusAI.Spatial.Program.Providers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialProgramProvidersTest::RunTest(const FString&)
{
	TestTrue(TEXT("Projection and path use the selected context, revision and route budget"), TestNavigation());
	TestTrue(TEXT("Visibility retains work through pending polls and cancellation"), TestVisibility());
	TestTrue(TEXT("Custom measurement lookup respects the registered ID and version"), TestExtension());
	return !HasAnyErrors();
}
#endif
}
