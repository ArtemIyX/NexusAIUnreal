#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "Spatial/SpatialUnrealCoordinates.h"
#include "AI/Navigation/NavQueryFilter.h"
#include "NavMesh/RecastNavMesh.h"
#include "Misc/AutomationTest.h"
#include <array>
#include <limits>

namespace Nexus::Spatial::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativeNavTest, "NexusAI.Spatial.Native.Navigation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativeNavTest::RunTest(const FString&)
{
	INexusSpatialNavFactory* Factory = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	if (!Factory)
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable NexusNavQueryUnreal to run the Recast fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	if (!TestTrue(TEXT("Build real navigation with a wall and an isolated platform"), World.Start() && World.FindWallTile(XY)))
	{
		return false;
	}
	RuntimeSupport::TShared<INavQuery> Nav;
	if (!TestTrue(TEXT("Create the native Recast provider"),
		Factory->Create(*World.GetWorld(), Nav) == ESpatialStatus::Ready && Nav))
	{
		return false;
	}
	const FSpatialRevision Revision{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialNavLease Lease;
	if (!TestTrue(TEXT("Capture actual Recast wall segments into an independent immutable lease"),
		Nav->AcquireTile(Revision, Lease) == ESpatialStatus::Ready && Lease && Lease->GetRevision() == Revision
			&& !Lease->GetBoundaries().empty() && Lease->GetBoundaries()[0].Kind == ESpatialBoundaryKind::Unknown))
	{
		return false;
	}

	FSpatialNavLocation Origin;
	std::array<FSpatialNavLocation, 2> Destinations;
	constexpr double Radius = 0.8;
	if (!TestTrue(TEXT("Project origin, opposite wall side and disconnected island"),
		Nav->Project(Revision, {{-2.0, 1.5, 0.2}, Radius}, Origin) == ESpatialStatus::Ready
			&& Nav->Project(Revision, {{2.0, 1.5, 0.2}, Radius}, Destinations[0]) == ESpatialStatus::Ready
			&& Nav->Project(Revision, {{13.5, 0.0, 0.2}, Radius}, Destinations[1]) == ESpatialStatus::Ready))
	{
		return false;
	}
	const FSpatialNavLocation Before = Origin;
	constexpr double Huge = std::numeric_limits<double>::max();
	const double WorldEdge = FSpatialUnrealCoordinates::MaxMetres;
	TestTrue(TEXT("Scalar position, radius and combined bounds reject before constructing UE vectors"),
		Nav->Project(Revision, {{Huge, 0, 0}, Radius}, Origin) == ESpatialStatus::InvalidInput
			&& Nav->Project(Revision, {Origin.Position, Huge}, Origin) == ESpatialStatus::InvalidInput
			&& Nav->Project(Revision, {{WorldEdge, 0, 0}, Radius}, Origin) == ESpatialStatus::InvalidInput
			&& Origin.Position == Before.Position && Origin.Polygon == Before.Polygon);

	constexpr FSpatialPathResult Sentinel{321.0, true};
	std::array<FSpatialPathResult, Destinations.size()> Results{Sentinel, Sentinel};
	constexpr double MaxCost = 80.0;
	constexpr std::size_t OriginOnly = 1;
	TestTrue(TEXT("Hard discovered node cap preserves every caller result"),
		Nav->TestReachability(Revision, {Origin, Destinations, MaxCost, OriginOnly}, Results)
			== ESpatialStatus::SearchBudgetExhausted && Results[0].Cost == Sentinel.Cost && Results[1].Cost == Sentinel.Cost);
	TestTrue(TEXT("One search reports the path around the wall and the disconnected target in order"),
		Nav->TestReachability(Revision, {Origin, Destinations, MaxCost}, Results) == ESpatialStatus::Ready
			&& Results[0].bIsReachable && Results[0].Cost > 4.0 && !Results[1].bIsReachable);
	FSpatialRevision Replacement = Revision;
	++Replacement.Navigation;
	FSpatialNavLease Updated;
	TestTrue(TEXT("A newer nav revision disqualifies old queries and retains old copied boundaries"),
		Nav->AcquireTile(Replacement, Updated) == ESpatialStatus::Ready
			&& Nav->AcquireTile(Revision, Updated) == ESpatialStatus::StaleRevision && Updated
			&& Updated->GetRevision() == Replacement && Lease->GetRevision() == Revision);
	const FSharedConstNavQueryFilter Filter = World.GetMesh()->GetDefaultQueryFilter();
	if (!TestTrue(TEXT("Native nav has a default query filter"), Filter.IsValid()))
	{
		return false;
	}
	// The disposable mesh owns this filter. Exclude all flags to exercise one shared eligibility rule.
	FNavigationQueryFilter& MutableFilter = const_cast<FNavigationQueryFilter&>(*Filter);
	const uint16 PreviousExclude = World.GetMesh()->GetDefaultForbiddenFlags();
	World.GetMesh()->SetDefaultForbiddenFlags(std::numeric_limits<uint16>::max());
	FSpatialRevision Filtered = Replacement;
	++Filtered.Navigation;
	FSpatialNavLease Excluded;
	Results = {Sentinel, Sentinel};
	TestTrue(TEXT("Default flag exclusions apply to boundaries, projection and graph endpoints"),
		Nav->AcquireTile(Filtered, Excluded) == ESpatialStatus::Ready && Excluded && Excluded->GetBoundaries().empty()
			&& Nav->Project(Filtered, {Before.Position, Radius}, Origin) == ESpatialStatus::Empty
			&& Nav->TestReachability(Filtered, {Before, Destinations, MaxCost}, Results) == ESpatialStatus::StaleRevision
			&& Origin.Polygon == Before.Polygon && Results[0].Cost == Sentinel.Cost && Results[1].Cost == Sentinel.Cost);
	World.GetMesh()->SetDefaultForbiddenFlags(PreviousExclude);
	std::array<float, RECAST_MAX_AREAS> AreaCosts{};
	std::array<float, RECAST_MAX_AREAS> EntryCosts{};
	MutableFilter.GetAllAreaCosts(AreaCosts.data(), EntryCosts.data(), RECAST_MAX_AREAS);
	const uint8 Area = static_cast<uint8>(World.GetMesh()->GetPolyAreaID(Before.Polygon));
	MutableFilter.SetExcludedArea(Area);
	++Filtered.Navigation;
	TestTrue(TEXT("Explicitly excluded areas cannot be projected or searched"),
		Nav->AcquireTile(Filtered, Excluded) == ESpatialStatus::Ready
			&& Nav->Project(Filtered, {Before.Position, Radius}, Origin) == ESpatialStatus::Empty
			&& Nav->TestReachability(Filtered, {Before, Destinations, MaxCost}, Results) == ESpatialStatus::StaleRevision
			&& Results[0].Cost == Sentinel.Cost && Results[1].Cost == Sentinel.Cost);

	MutableFilter.SetAreaCost(Area, AreaCosts[Area]);
	MutableFilter.SetFixedAreaEnteringCost(Area, EntryCosts[Area]);

	if (!TestTrue(TEXT("Replace the world's default Recast mesh and rebuild the test geometry"),
		World.ReplaceNavigation() && World.FindWallTile(XY)))
	{
		return false;
	}
	const FSpatialRevision NewWorldMesh{{Revision.Key.World, World.GetTileId(XY)}, Revision.Tile + 1, 1, 1};
	FSpatialNavLease Fresh = Lease;
	TestTrue(TEXT("Old mesh revisions cannot use native identities from the replacement mesh"),
		Nav->AcquireTile(Revision, Fresh) == ESpatialStatus::StaleRevision && Fresh.get() == Lease.get()
			&& Nav->Project(Filtered, {Before.Position, Radius}, Origin) == ESpatialStatus::StaleRevision);
	TestTrue(TEXT("Monotonic tile generation admits the replacement mesh"),
		Nav->AcquireTile(NewWorldMesh, Fresh) == ESpatialStatus::Ready && Fresh && Fresh->GetRevision() == NewWorldMesh
			&& Nav->Project(NewWorldMesh, {Before.Position, Radius}, Origin) == ESpatialStatus::Ready);
	World.Stop();
	TestTrue(TEXT("An acquired navigation snapshot is readable after mesh replacement and world teardown"),
		Lease->GetRevision() == Revision && !Lease->GetBoundaries().empty());
	return true;
}
}
#endif
