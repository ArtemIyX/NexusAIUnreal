#include "SpatialWorldFixture.h"
#include "SpatialTestNavFactory.h"
#include "SpatialTestPhysicsFactory.h"
#include "Spatial/NexusSpatialWorldSubsystem.h"
#include "Features/IModularFeatures.h"
#include "Misc/AutomationTest.h"

#if WITH_EDITOR
#include "Spatial/SpatialEditorPreviewSession.h"
#endif

#include <array>

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
namespace Nexus::Spatial::Tests
{
class FSpatialBaselineFactories
{
public:
	explicit FSpatialBaselineFactories(FSpatialWorldProbe& Probe) : Nav(Probe), Physics(Probe)
	{
		Registry.RegisterModularFeature(Nav.GetFeatureName(), &Nav);
		Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	}

	~FSpatialBaselineFactories()
	{
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.UnregisterModularFeature(Nav.GetFeatureName(), &Nav);
	}

	void ReplacePhysics()
	{
		Registry.UnregisterModularFeature(Physics.GetFeatureName(), &Physics);
		Registry.RegisterModularFeature(Physics.GetFeatureName(), &Physics);
	}

	[[nodiscard]] static bool IsIsolated()
	{
		IModularFeatures& Features = IModularFeatures::Get();
		return Features.GetModularFeatureImplementationCount(INexusSpatialNavFactory::GetFeatureName()) == 0
			&& Features.GetModularFeatureImplementationCount(INexusSpatialPhysicsFactory::GetFeatureName()) == 0;
	}

private:
	IModularFeatures& Registry = IModularFeatures::Get();
	FSpatialTestNavFactory Nav;
	FSpatialTestPhysicsFactory Physics;
};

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
	if (!FSpatialBaselineFactories::IsIsolated())
	{
		AddInfo(TEXT("SKIPPED: baseline requires an isolated -DisablePlugins=NexusNavQueryUnreal,NexusPhysicsQueryUnreal run."));
		return true;
	}
	FSpatialWorldProbe Probe;
	FSpatialBaselineFactories Factories(Probe);
	FSpatialWorldFixture World;
	if (!TestTrue(TEXT("Baseline world starts"), World.Start()))
	{
		return false;
	}
	UNexusSpatialWorldSubsystem& Host = *World.GetHost();
	constexpr FSpatialRevision Revision{{1, 9}, 1, 1, 1};
	FSpatialTileHandle Tile;
	if (!TestTrue(TEXT("Register baseline tile"), Host.RegisterTile(Revision.Key, Tile) == ESpatialStatus::Ready)
		|| !TestTrue(TEXT("Queue before navigation is available"), Host.RequestTile(Tile, Revision) == ESpatialStatus::Pending))
	{
		return false;
	}

	std::array<FSpatialBaselineTileStep, 4> TileTrace;
	FSpatialTileObservation Observation;
	for (std::size_t Index = 0; Index < TileTrace.size(); ++Index)
	{
		if (Index == 1)
		{
			const std::array<FSpatialBoundary, 1> Wall{{{1, 1, {0, -1, 0}, {0, 1, 0}, ESpatialBoundaryKind::Obstacle}}};
			if (!TestTrue(TEXT("Delayed navigation publishes immutable input"),
				FSpatialNavSnapshot::Create(Revision, Wall, Probe.Snapshots[0]) == ESpatialStatus::Ready)
				|| !TestTrue(TEXT("Retry after navigation publication"), Host.RequestTile(Tile, Revision) == ESpatialStatus::Pending))
			{
				return false;
			}
		}
		World.Step();
		if (!TestTrue(TEXT("Baseline tile remains observable"), Host.ObserveTile(Tile, Observation) == ESpatialStatus::Ready))
		{
			return false;
		}
		TileTrace[Index] = {Observation.Status, Probe.Admissions, Probe.Submissions, static_cast<bool>(Observation.Active)};
	}
	constexpr std::array<FSpatialBaselineTileStep, TileTrace.size()> ExpectedTiles{{
		{ESpatialStatus::Unavailable, 1, 0, false},
		{ESpatialStatus::Pending, 2, 0, false},
		{ESpatialStatus::Pending, 2, 1, false},
		{ESpatialStatus::Ready, 2, 1, true}
	}};
	for (std::size_t Index = 0; Index < TileTrace.size(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("Tile trace step %llu matches fixed admission and publication baseline"),
			static_cast<unsigned long long>(Index + 1)), TileTrace[Index] == ExpectedTiles[Index]);
	}
	if (!TestTrue(TEXT("Publication contains expected obstacle and revision"), Observation.Active
		&& Observation.Active->GetRevision() == Revision && !Observation.Active->FindObstacle(17).empty()))
	{
		return false;
	}
	const FSpatialCoverLease Retained = Observation.Active;

	FSpatialWorldQueryRequest Query;
	Query.Tile = Tile;
	Query.Revision = Revision;
	Query.Definition.Id = 81;
	Query.Definition.ResultLimit = 1;
	Query.Origin = {-1, 0, 0};
	Query.Target = {2, 0, 0.65};
	Query.Requester = 1;
	Query.Sequence = 1;
	FSpatialCookedQueryLease Definition;
	if (!TestTrue(TEXT("Baseline preview definition cooks"),
		FSpatialCookedQuery::Cook(Query.Definition, Definition) == ESpatialStatus::Ready))
	{
		return false;
	}
	Editor::FSpatialEditorPreviewSession Preview;
	std::array<ESpatialStatus, 9> QueryTrace;
	QueryTrace[0] = Preview.Begin(Host, Definition, Query);
	Probe.bHoldsResults = true;
	World.Step();
	QueryTrace[1] = Preview.Advance();
	QueryTrace[2] = Preview.Cancel();
	World.Step();
	QueryTrace[3] = Preview.Advance();
	TestEqual(TEXT("Cancellation is requested once while its provider result is held"), Probe.Cancellations, 1U);
	Probe.bHoldsResults = false;
	World.Step();
	QueryTrace[4] = Preview.Advance();
	TestEqual(TEXT("Cancellation drains exactly one provider ticket"), Probe.CancelledPolls, 1U);

	++Query.Sequence;
	QueryTrace[5] = Preview.Begin(Host, Definition, Query);
	Probe.bHoldsResults = true;
	World.Step();
	Preview.Abandon();
	QueryTrace[6] = Preview.Advance();
	TestFalse(TEXT("Preview abandonment immediately releases client pending ownership"), Preview.IsPending());
	Probe.bHoldsResults = false;
	World.Step();
	TestEqual(TEXT("Abandoned preview is drained by the host"), Probe.CancelledPolls, 2U);

	++Query.Sequence;
	QueryTrace[7] = Preview.Begin(Host, Definition, Query);
	Probe.bHoldsResults = true;
	World.Step();
	Factories.ReplacePhysics();
	QueryTrace[8] = Preview.Advance();
	constexpr std::array<ESpatialStatus, QueryTrace.size()> ExpectedQueries{{
		ESpatialStatus::Pending, ESpatialStatus::Pending, ESpatialStatus::Ready,
		ESpatialStatus::Pending, ESpatialStatus::Cancelled, ESpatialStatus::Pending,
		ESpatialStatus::Cancelled, ESpatialStatus::Pending, ESpatialStatus::StaleRevision
	}};
	for (std::size_t Index = 0; Index < QueryTrace.size(); ++Index)
	{
		TestTrue(FString::Printf(TEXT("Ordered preview status %llu matches fixed baseline"),
			static_cast<unsigned long long>(Index)), QueryTrace[Index] == ExpectedQueries[Index]);
	}
	TestEqual(TEXT("Replacement detaches the old provider exactly once"), Probe.Shutdowns, 1U);
	TestEqual(TEXT("Replacement drains the final held ticket without client participation"), Probe.CancelledPolls, 3U);
	TestFalse(TEXT("Provider teardown leaves no pending native ticket"), Probe.bDestroyedWithPending);
	TestFalse(TEXT("Stale preview releases pending ownership"), Preview.IsPending());
	TestEqual(TEXT("Cancelled and stale previews never publish a result"), Preview.GetResult().Count, std::size_t{0});
	TestTrue(TEXT("Provider replacement makes the old tile handle stale"),
		Host.ObserveTile(Tile, Observation) == ESpatialStatus::StaleRevision);
	World.Stop();
	return TestTrue(TEXT("Retained cover bytes survive provider replacement and world teardown"),
		Retained->GetRevision() == Revision && !Retained->GetBytes().empty());
}
}
#endif
