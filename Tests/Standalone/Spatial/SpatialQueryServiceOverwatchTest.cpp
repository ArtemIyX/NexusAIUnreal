#include "SpatialQueryServiceTest.h"
#include "SpatialOverwatchTestScene.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace Nexus::Spatial::Tests
{
class FSpatialOverwatchServiceFixture
{
public:
	using FFixture = FSpatialOverwatchTestScene;
	using FScene = FFixture::FScene;
	using FTickets = std::array<FSpatialQueryServiceTicket, 4>;
	using FResults = std::array<FSpatialQueryResult, FTickets{}.size()>;

	[[nodiscard]] bool Start() noexcept;
	[[nodiscard]] bool Reject(const FSpatialQueryServiceRequest& Request, ESpatialStatus Expected) noexcept;
	[[nodiscard]] bool RunSingleRaySlices(const FTickets& Tickets, FResults& Results) noexcept;
	[[nodiscard]] static bool BuildExposure(const FSpatialRevision& Revision, FSpatialExposureLease& Out) noexcept;

	static constexpr FSpatialQueryServiceTicket TicketSentinel{4, 7};
	FFixture Fixture;
	FSpatialQueryServiceTestNav Nav{Fixture.Scene.Nav};
	FSpatialQueryService Service;
};

bool FSpatialOverwatchServiceFixture::Start() noexcept
{
	return Fixture.Build() && Service.Prepare(Nav, Fixture.Scene.Physics) == ESpatialStatus::Ready
		&& Service.SetTileRevision(FScene::Initial.Key, &FScene::Initial) == ESpatialStatus::Ready;
}

bool FSpatialOverwatchServiceFixture::Reject(const FSpatialQueryServiceRequest& Request, ESpatialStatus Expected) noexcept
{
	FSpatialQueryServiceTicket Ticket = TicketSentinel;
	return Service.Submit(Request, Ticket) == Expected && Ticket == TicketSentinel && Service.IsDrained();
}

bool FSpatialOverwatchServiceFixture::BuildExposure(const FSpatialRevision& Revision, FSpatialExposureLease& Out) noexcept
{
	constexpr FSpatialExposureGrid Grid{-4, -4, 8, 1, 1};
	constexpr std::array<FSpatialExposureCell, 1> Samples{{{0.25F, true}}};
	return FSpatialExposureRaster::Build(Revision, Grid, Samples, Out) == ESpatialStatus::Ready;
}

bool FSpatialOverwatchServiceFixture::RunSingleRaySlices(const FTickets& Tickets, FResults& Results) noexcept
{
	constexpr std::size_t ExpectedRays = FTickets{}.size() * FFixture::Samples.size() * 2;
	std::array<bool, FTickets{}.size()> Acknowledged{};
	std::size_t Terminal = 0;
	std::size_t Dispatched = 0;
	for (std::size_t Step = 0; Step <= ExpectedRays; ++Step)
	{
		Fixture.Scene.Physics.Finish();
		if (Service.Tick({0, 0, 1}) != ESpatialStatus::Ready)
		{
			return false;
		}
		Dispatched += Service.GetTickStats().RaysDispatched;
		for (std::size_t Index = 0; Index < Tickets.size(); ++Index)
		{
			if (Acknowledged[Index])
			{
				continue;
			}
			const ESpatialStatus Status = Service.Poll(Tickets[Index], Results[Index]);
			if (Status == ESpatialStatus::Ready)
			{
				Acknowledged[Index] = true;
				++Terminal;
			}
			else if (Status != ESpatialStatus::Pending)
			{
				return false;
			}
		}
	}
	return Terminal == Tickets.size() && Dispatched == ExpectedRays && Service.IsDrained();
}

bool FSpatialQueryServiceTest::CheckOverwatchAdmission() noexcept
{
	using FFixture = FSpatialOverwatchServiceFixture::FFixture;
	using FScene = FFixture::FScene;
	FSpatialOverwatchServiceFixture Case;
	if (!Case.Start())
	{
		return false;
	}
	FSpatialQueryServiceRequest Request{Case.Fixture.Input(), 1, 1, 1};
	const FSpatialQueryRequest Valid = Request.Query;
	FSpatialOverwatchRequest& Overwatch = *Request.Query.Overwatch;
	Overwatch.Samples = {};
	if (!Case.Reject(Request, ESpatialStatus::InvalidInput))
	{
		return false;
	}
	std::array<FSpatialObservationSample, FSpatialOverwatchDefinition::MaxSamples + 1> Oversized;
	Oversized.fill(FFixture::Samples[0]);
	Overwatch.Samples = Oversized;
	if (Case.Service.CanSubmit(Request) != ESpatialStatus::InvalidInput || !Case.Reject(Request, ESpatialStatus::InvalidInput))
	{
		return false;
	}
	std::array<FSpatialObservationSample, FFixture::Samples.size()> Samples = FFixture::Samples;
	Overwatch.Samples = Samples;
	Samples[0].Aim.X = std::numeric_limits<double>::quiet_NaN();
	if (!Case.Reject(Request, ESpatialStatus::InvalidInput))
	{
		return false;
	}
	Samples[0] = FFixture::Samples[0];
	Samples[0].Weight = 0.0;
	if (!Case.Reject(Request, ESpatialStatus::InvalidInput))
	{
		return false;
	}
	for (FSpatialObservationSample& Sample : Samples)
	{
		Sample.Weight = std::numeric_limits<double>::max();
	}
	if (!Case.Reject(Request, ESpatialStatus::InvalidInput))
	{
		return false;
	}
	Request.Query = Valid;
	Request.Query.Navigation.reset();
	if (!Case.Reject(Request, ESpatialStatus::Unavailable))
	{
		return false;
	}
	Request.Query = Valid;
	if (FSpatialNavSnapshot::Create(FScene::Updated, {}, Request.Query.Navigation) != ESpatialStatus::Ready
		|| !Case.Reject(Request, ESpatialStatus::StaleRevision))
	{
		return false;
	}
	Request.Query = Valid;
	Request.Query.Cover.reset();
	Request.Query.Overwatch->Terrain.reset();
	if (!Case.Reject(Request, ESpatialStatus::Unavailable))
	{
		return false;
	}
	Request.Query = Valid;
	constexpr FSpatialTerrainGrid Grid{0, 0, 1, 1, 1, 1};
	constexpr std::array<FSpatialTerrainSample, 1> Heights{{{0, true}}};
	if (FSpatialTerrainTile::Build(FScene::Updated, Grid, Heights, Request.Query.Overwatch->Terrain) != ESpatialStatus::Ready
		|| !Case.Reject(Request, ESpatialStatus::StaleRevision))
	{
		return false;
	}
	Request.Query = Valid;
	if (!FSpatialOverwatchServiceFixture::BuildExposure(FScene::Updated, Request.Query.Path.Exposure)
		|| !Case.Reject(Request, ESpatialStatus::StaleRevision))
	{
		return false;
	}
	Request.Query = Valid;
	Request.Query.bCollectDiagnostics = true;
	{
		const RuntimeSupport::FAllocationFailureScope Fault(0);
		if (!Case.Reject(Request, ESpatialStatus::AllocationFailure))
		{
			return false;
		}
	}
	FSpatialQueryServiceTicket Ticket;
	FSpatialQueryResult Out;
	Out.DefinitionId = FScene::ResultSentinel;
	return Case.Service.Submit(Request, Ticket) == ESpatialStatus::Pending
		&& Case.Service.RequestCancel(Ticket) == ESpatialStatus::Ready
		&& Case.Service.Tick({}) == ESpatialStatus::Ready && Case.Service.Poll(Ticket, Out) == ESpatialStatus::Cancelled
		&& Out.DefinitionId == FScene::ResultSentinel && Case.Service.IsDrained();
}

bool FSpatialQueryServiceTest::CheckOverwatchGrouping() noexcept
{
	using FFixture = FSpatialOverwatchServiceFixture::FFixture;
	using FScene = FFixture::FScene;
	using FCppAllocation = Attention::Tests::FAttentionAllocationProbe;
	using FRuntimeAllocation = RuntimeSupport::FFallibleAllocation;
	FSpatialOverwatchServiceFixture Case;
	FSpatialExposureLease Exposure;
	FSpatialExposureLease Distinct;
	if (!Case.Start() || !Case.BuildExposure(FScene::Initial, Exposure) || !Case.BuildExposure(FScene::Initial, Distinct))
	{
		return false;
	}
	std::array<FSpatialObservationSample, FFixture::Samples.size()> Samples = FFixture::Samples;
	FSpatialQueryServiceRequest Request{Case.Fixture.Input(), 1, 1, 1};
	Request.Query.Overwatch->Samples = Samples;
	Request.Query.Path.Exposure = Exposure;
	FSpatialOverwatchServiceFixture::FTickets Tickets;
	const std::size_t BeforeCpp = FCppAllocation::GetCount();
	const std::size_t BeforeRuntime = FRuntimeAllocation::AllocationAttempts();
	if (Case.Service.Submit(Request, Tickets[0]) != ESpatialStatus::Pending)
	{
		return false;
	}
	std::swap(Samples[0].Weight, Samples[1].Weight);
	++Request.Requester;
	if (Case.Service.Submit(Request, Tickets[1]) != ESpatialStatus::Pending)
	{
		return false;
	}
	Samples = FFixture::Samples;
	++Request.Requester;
	constexpr float ExposureWeight = 2.0F;
	Request.Query.Path.Profile = FSpatialPathProfile::MinExposure(ExposureWeight);
	if (Case.Service.Submit(Request, Tickets[2]) != ESpatialStatus::Pending)
	{
		return false;
	}
	++Request.Requester;
	Request.Query.Path.Profile = {};
	Request.Query.Path.Exposure = Distinct;
	if (Case.Service.Submit(Request, Tickets[3]) != ESpatialStatus::Pending)
	{
		return false;
	}
	Samples.fill({});
	Request.Query = {};
	Exposure.reset();
	Distinct.reset();
	Case.Fixture.Scene.Cover.reset();
	Case.Fixture.Scene.Navigation.reset();
	Case.Fixture.Terrain.reset();

	if (Case.Service.Tick({4, 1, 0}) != ESpatialStatus::Ready || Case.Nav.Calls != 1
		|| Case.Service.GetTickStats().NavigationMembers != 2 || Case.Service.GetTickStats().NavigationDeferred != 2
		|| Case.Nav.LastDestinations != 2 || Case.Service.Tick({0, 2, 0}) != ESpatialStatus::Ready
		|| Case.Nav.Calls != 3 || Case.Service.GetTickStats().NavigationMembers != 2)
	{
		return false;
	}
	FSpatialOverwatchServiceFixture::FResults Results;
	if (!Case.RunSingleRaySlices(Tickets, Results)
		|| FCppAllocation::GetCount() != BeforeCpp || FRuntimeAllocation::AllocationAttempts() != BeforeRuntime)
	{
		return false;
	}
	for (const FSpatialQueryResult& Out : Results)
	{
		if (Out.Count != 2 || Out.Revision != FScene::Initial || Out.TerrainRevision != FScene::Initial
			|| Out.ExposureRevision != FScene::Initial || Out.Rows[0].VisibleFraction != FFixture::RidgeScore)
		{
			return false;
		}
	}
	const FSpatialQueryRow& Charged = Results[2].Rows[0];
	constexpr double CostTolerance = 1.0e-12;
	return Results[0].Rows[0].Key == FFixture::RidgeKey && Results[1].Rows[0].Key == FFixture::CoverKey
		&& Charged.Key == FFixture::RidgeKey && Results[3].Rows[0].Key == FFixture::RidgeKey
		&& Charged.PathExposure > 0.0 && Charged.PathCost > Results[0].Rows[0].PathCost
		&& std::abs(Charged.PathCost - Charged.PathDistance - ExposureWeight * Charged.PathExposure) < CostTolerance;
}

bool FSpatialQueryServiceTest::CheckOverwatchBudget() noexcept
{
	using FFixture = FSpatialOverwatchServiceFixture::FFixture;
	FSpatialOverwatchServiceFixture Case;
	if (!Case.Start())
	{
		return false;
	}
	FSpatialQueryServiceRequest Request{Case.Fixture.Input(), 1, 1, 1};
	Request.Query.Overwatch->Definition.RayLimit = FFixture::Samples.size() + 1;
	FSpatialQueryServiceTicket Ticket;
	if (Case.Service.Submit(Request, Ticket) != ESpatialStatus::Pending)
	{
		return false;
	}
	FSpatialQueryResult Out;
	Out.DefinitionId = FFixture::FScene::ResultSentinel;
	for (std::size_t Step = 0; Step <= Request.Query.Overwatch->Definition.RayLimit; ++Step)
	{
		Case.Fixture.Scene.Physics.Finish();
		if (Case.Service.Tick({1, 1, 1}) != ESpatialStatus::Ready)
		{
			return false;
		}
		const ESpatialStatus Status = Case.Service.Poll(Ticket, Out);
		if (Status != ESpatialStatus::Pending)
		{
			return Status == ESpatialStatus::RayBudgetExhausted && Out.DefinitionId == FFixture::FScene::ResultSentinel
				&& Case.Service.IsDrained();
		}
	}
	return false;
}

bool FSpatialQueryServiceTest::CheckOverwatchDrain(bool bUseStale) noexcept
{
	using FScene = FSpatialOverwatchServiceFixture::FScene;
	FSpatialOverwatchServiceFixture Case;
	if (!Case.Start())
	{
		return false;
	}
	FSpatialQueryServiceTicket Ticket;
	if (Case.Service.Submit({Case.Fixture.Input(), 1, 1, 1}, Ticket) != ESpatialStatus::Pending
		|| Case.Service.Tick({1, 1, 1}) != ESpatialStatus::Ready || Case.Service.GetTickStats().RaysDispatched != 1)
	{
		return false;
	}
	const ESpatialStatus Retired = bUseStale ? Case.Service.SetTileRevision(FScene::Initial.Key, &FScene::Updated)
		: Case.Service.RequestCancel(Ticket);
	FSpatialQueryResult Out;
	Out.DefinitionId = FScene::ResultSentinel;
	if (Retired != ESpatialStatus::Ready || Case.Service.Tick({}) != ESpatialStatus::Ready
		|| Case.Service.Poll(Ticket, Out) != ESpatialStatus::Pending || Out.DefinitionId != FScene::ResultSentinel
		|| Case.Fixture.Scene.Physics.GetCancelCount() != 1 || Case.Service.IsDrained())
	{
		return false;
	}
	Case.Fixture.Scene.Physics.Finish();
	const ESpatialStatus Expected = bUseStale ? ESpatialStatus::StaleRevision : ESpatialStatus::Cancelled;
	return Case.Service.Tick({}) == ESpatialStatus::Ready && Case.Service.Poll(Ticket, Out) == Expected
		&& Out.DefinitionId == FScene::ResultSentinel && Case.Service.IsDrained();
}
}
