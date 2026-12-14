#include "SpatialWorldFixture.h"
#include "SpatialPreviewTestFactories.h"
#include "Spatial/SpatialCoverGenerator.h"
#include "Spatial/SpatialQueryService.h"
#include "Spatial/SpatialEditorPreviewController.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Spatial::Tests
{
struct FSpatialBaselineTileStep
{
	ESpatialStatus Status;
	std::size_t Admissions;
	std::uint32_t Submissions;
	bool bPublished;
	bool operator==(const FSpatialBaselineTileStep&) const = default;
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialRuntimeBaselineTest, "NexusAI.Spatial.WorldHost.Baseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSpatialRuntimeBaselineTest::RunTest(const FString&)
{
	using FFactories = FSpatialPreviewTestFactories;
	if (!FFactories::IsIsolated())
	{
		AddInfo(TEXT("SKIPPED: baseline requires isolated fake providers with native companion plugins disabled."));
		return true;
	}
	FSpatialWorldProbe Probe;
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Baseline external world starts"), World.Start())) { return false; }
	FSpatialTestNavFactory NavigationFactory(Probe);
	FSpatialTestPhysicsFactory PhysicsFactory(Probe);
	RuntimeSupport::TShared<INavQuery> Navigation;
	RuntimeSupport::TShared<INexusSpatialPhysicsProvider> Physics;
	if (!TestTrue(TEXT("Create explicit external provider owners"), NavigationFactory.Create(*World.GetWorld(), Navigation) == ESpatialStatus::Ready
		&& PhysicsFactory.Create(*World.GetWorld(), Physics) == ESpatialStatus::Ready)) { return false; }
	constexpr auto Revision = FFactories::Initial;
	FSpatialCoverGenerator Generator;
	if (!TestTrue(TEXT("Prepare legacy portable characterization"), Generator.Prepare({}) == ESpatialStatus::Ready)) { return false; }
	FSpatialCoverLease Cover;
	std::array<FSpatialBaselineTileStep, 4> TileTrace;
	auto Record = [&](std::size_t Index, ESpatialStatus Status)
	{
		TileTrace[Index] = {Status, Probe.Admissions, Probe.Submissions, static_cast<bool>(Cover)};
	};
	Record(0, Generator.Begin(*Navigation, *Physics, Revision));
	if (!TestTrue(TEXT("Delayed navigation publishes immutable input"), FFactories::Publish(Probe, Revision))) { return false; }
	if (!TestTrue(TEXT("Prepare the next portable job after failed acquisition"), Generator.Prepare({}) == ESpatialStatus::Ready)) { return false; }
	Record(1, Generator.Begin(*Navigation, *Physics, Revision));
	Physics->Pump();
	Record(2, Generator.Advance(Revision, Cover));
	Physics->Pump();
	Record(3, Generator.Advance(Revision, Cover));
	constexpr std::array<FSpatialBaselineTileStep, 4> ExpectedTiles{{
		{ESpatialStatus::Unavailable, 1, 0, false}, {ESpatialStatus::Pending, 2, 0, false},
		{ESpatialStatus::Pending, 2, 1, false}, {ESpatialStatus::Ready, 2, 1, true}
	}};
	for (std::size_t Index = 0; Index < TileTrace.size(); ++Index)
	{
		if (TileTrace[Index] != ExpectedTiles[Index])
		{
			AddInfo(FString::Printf(TEXT("BaselineDiag step=%llu actual=%u/%llu/%u/%d expected=%u/%llu/%u/%d"),
				static_cast<uint64>(Index), static_cast<unsigned>(TileTrace[Index].Status), static_cast<uint64>(TileTrace[Index].Admissions),
				TileTrace[Index].Submissions, TileTrace[Index].bPublished, static_cast<unsigned>(ExpectedTiles[Index].Status),
				static_cast<uint64>(ExpectedTiles[Index].Admissions), ExpectedTiles[Index].Submissions, ExpectedTiles[Index].bPublished));
		}
		TestTrue(FString::Printf(TEXT("Portable tile characterization %llu preserves fixed baseline"), static_cast<uint64>(Index)),
			TileTrace[Index] == ExpectedTiles[Index]);
	}
	if (!TestTrue(TEXT("Portable characterization publishes a retained cover lease"), static_cast<bool>(Cover)))
	{ Physics->BeginShutdown(); return false; }
	TestTrue(TEXT("Cover retains exact obstacle and revision"), Cover->GetRevision() == Revision && !Cover->FindObstacle(17).empty());
	FSpatialQueryService Service;
	if (!TestTrue(TEXT("Prepare legacy query characterization outside any world clock"),
		Service.Prepare(*Navigation, *Physics) == ESpatialStatus::Ready && Service.SetTileRevision(Revision.Key, &Revision) == ESpatialStatus::Ready))
	{ Physics->BeginShutdown(); return false; }
	FSpatialQueryServiceRequest Request;
	Request.Query.Revision = Revision;
	Request.Query.Definition.Id = 81;
	Request.Query.Definition.ResultLimit = 1;
	Request.Query.Origin = {{-1, 0, 0}, 1};
	Request.Query.Target = {2, 0, 0.65};
	Request.Query.Cover = Cover;
	Request.Query.Navigation = Probe.Snapshots[0];
	Request.Requester = 1; Request.Sequence = 1;
	std::array<ESpatialStatus, 9> QueryTrace{};
	FSpatialQueryServiceTicket Ticket;
	FSpatialQueryResult Output;
	constexpr FSpatialQueryServiceBudget DispatchBudget{4, 2, 64};
	auto ReachNative = [&]()
	{
		const auto Before = Probe.Submissions;
		for (std::size_t Step = 0; Step < 64 && Probe.Submissions == Before; ++Step)
		{
			Physics->Pump();
			if (!TestTrue(TEXT("Portable query dispatch accepts its explicit admission, navigation and ray budget"),
				Service.Tick(DispatchBudget) == ESpatialStatus::Ready)) { return false; }
		}
		return Probe.Submissions > Before;
	};
	auto Drain = [&]()
	{
		ESpatialStatus Status = ESpatialStatus::Pending;
		for (std::size_t Step = 0; Step < 64 && Status == ESpatialStatus::Pending; ++Step)
		{
			Physics->Pump();
			(void)Service.Tick({});
			Status = Service.Poll(Ticket, Output);
		}
		return Status;
	};
	Probe.bHoldsResults = true;
	QueryTrace[0] = Service.Submit(Request, Ticket);
	if (!TestTrue(TEXT("Accepted query reaches a held native ray ticket before cancellation"), ReachNative()))
	{ Physics->BeginShutdown(); return false; }
	QueryTrace[1] = Service.Poll(Ticket, Output);
	QueryTrace[2] = Service.RequestCancel(Ticket);
	Physics->Pump(); (void)Service.Tick({});
	QueryTrace[3] = Service.Poll(Ticket, Output);
	Probe.bHoldsResults = false;
	QueryTrace[4] = Drain();
	TestEqual(TEXT("Legacy cancellation drains one native ticket"), Probe.CancelledPolls, 1U);
	++Request.Sequence;
	Probe.bHoldsResults = true;
	QueryTrace[5] = Service.Submit(Request, Ticket);
	if (!TestTrue(TEXT("Accepted query reaches a held native ray ticket before cancellation"), ReachNative()))
	{ Physics->BeginShutdown(); return false; }
	(void)Service.RequestCancel(Ticket);
	Probe.bHoldsResults = false;
	QueryTrace[6] = Drain();
	TestEqual(TEXT("Legacy abandonment characterization drains second ticket"), Probe.CancelledPolls, 2U);
	++Request.Sequence;
	Probe.bHoldsResults = true;
	QueryTrace[7] = Service.Submit(Request, Ticket);
	if (!TestTrue(TEXT("Accepted query reaches a held native ray ticket before cancellation"), ReachNative()))
	{ Physics->BeginShutdown(); return false; }
	constexpr auto NewRevision = FFactories::Updated;
	(void)Service.SetTileRevision(Revision.Key, &NewRevision);
	Physics->BeginShutdown();
	Probe.bHoldsResults = false;
	QueryTrace[8] = Drain();
	constexpr std::array<ESpatialStatus, 9> ExpectedQueries{{
		ESpatialStatus::Pending, ESpatialStatus::Pending, ESpatialStatus::Ready,
		ESpatialStatus::Pending, ESpatialStatus::Cancelled, ESpatialStatus::Pending,
		ESpatialStatus::Cancelled, ESpatialStatus::Pending, ESpatialStatus::StaleRevision
	}};
	for (std::size_t Index = 0; Index < QueryTrace.size(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("Portable cancellation history %llu preserves fixed baseline"), static_cast<uint64>(Index)),
			QueryTrace[Index] == ExpectedQueries[Index]);
	}
	TestEqual(TEXT("Replacement detaches exactly one external provider"), Probe.Shutdowns, 1U);
	TestEqual(TEXT("Legacy stale ticket drains without its reader participating"), Probe.CancelledPolls, 3U);
	Service.BeginShutdown();
	(void)Service.Tick({0, 0, 0});
	Physics.reset(); Navigation.reset();
	World.Stop();
	return TestTrue(TEXT("Retained immutable cover survives provider and world destruction"),
		Cover->GetRevision() == Revision && !Cover->GetBytes().empty());
}
}
#endif
