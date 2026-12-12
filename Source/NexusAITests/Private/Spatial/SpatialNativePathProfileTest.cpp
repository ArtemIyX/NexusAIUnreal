#include "SpatialNativeWorld.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
#include "SpatialNativeFactoryLookup.h"
#include "Spatial/NexusSpatialNavFactory.h"
#include "NavMesh/RecastNavMesh.h"
#include "Misc/AutomationTest.h"
#include <array>
#include <cmath>
#include <limits>
#include <utility>

namespace Nexus::Spatial::Tests
{
class FSpatialNativePathProfiles
{
public:
	[[nodiscard]] static ESpatialStatus BuildExposure(const FSpatialRevision& Revision, FSpatialExposureLease& Out);
	[[nodiscard]] static bool CheckRasterCrossings(FAutomationTestBase& Test, const FSpatialRevision& Revision);
	[[nodiscard]] static bool CheckBounds(FAutomationTestBase& Test, INavQuery& Nav, ARecastNavMesh& Mesh,
		const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Query);
	[[nodiscard]] static bool CheckDestinationOrder(FAutomationTestBase& Test, INavQuery& Nav,
		const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Query, const FSpatialPathResult& Expected);
	[[nodiscard]] static bool Matches(const FSpatialPathResult& Left, const FSpatialPathResult& Right);
};

ESpatialStatus FSpatialNativePathProfiles::BuildExposure(const FSpatialRevision& Revision, FSpatialExposureLease& Out)
{
	constexpr FSpatialExposureGrid Grid{-12.0, -12.0, 1.0, 24, 24};
	constexpr std::size_t FirstExposedRow = 15;
	constexpr std::size_t FirstExposedColumn = 9;
	constexpr std::size_t LastExposedColumn = 15;
	std::array<FSpatialExposureCell, Grid.Width * Grid.Height> Cells;
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		const std::size_t X = Index % Grid.Width;
		const std::size_t Y = Index / Grid.Width;
		const bool bIsExposed = Y >= FirstExposedRow && X >= FirstExposedColumn && X < LastExposedColumn;
		Cells[Index] = {bIsExposed ? 1.0F : 0.0F, true};
	}
	return FSpatialExposureRaster::Build(Revision, Grid, Cells, Out);
}

bool FSpatialNativePathProfiles::CheckRasterCrossings(FAutomationTestBase& Test, const FSpatialRevision& Revision)
{
	constexpr FSpatialExposureGrid Grid{-1.0, -1.0, 1.0, 3, 3};
	std::array<FSpatialExposureCell, Grid.Width * Grid.Height> Cells;
	Cells.fill({0.0F, true});
	Cells[Grid.Width].bHasExposure = false;
	FSpatialExposureLease Raster;
	if (!Test.TestTrue(TEXT("Build the near-corner raster"),
		FSpatialExposureRaster::Build(Revision, Grid, Cells, Raster) == ESpatialStatus::Ready))
	{
		return false;
	}
	const double Above = std::nextafter(1.0, 2.0);
	constexpr FSpatialPoint Start{-1.0, -1.0, 0.0};
	const FSpatialPoint End{1.0, Above, 0.0};
	const double Expected = (Above - 1.0) / (2.0 * (Above + 1.0));
	ESpatialExposureCoverage ForwardCoverage = ESpatialExposureCoverage::StaticFallback;
	ESpatialExposureCoverage ReverseCoverage = ESpatialExposureCoverage::StaticFallback;
	const double Forward = Raster->Measure(Start, End, ForwardCoverage);
	const double Reverse = Raster->Measure(End, Start, ReverseCoverage);
	constexpr double RelativeTolerance = 1.0e-12;
	return Test.TestTrue(TEXT("Native raster preserves a positive one-ULP corner interval in both directions"),
		ForwardCoverage == ESpatialExposureCoverage::Incomplete && ReverseCoverage == ForwardCoverage
			&& std::abs(Forward / Expected - 1.0) < RelativeTolerance && Reverse == Forward);
}

bool FSpatialNativePathProfiles::Matches(const FSpatialPathResult& Left, const FSpatialPathResult& Right)
{
	return Left.bIsReachable == Right.bIsReachable && Left.Cost == Right.Cost && Left.Distance == Right.Distance
		&& Left.IntegratedExposure == Right.IntegratedExposure && Left.ExposureCoverage == Right.ExposureCoverage;
}

bool FSpatialNativePathProfiles::CheckDestinationOrder(FAutomationTestBase& Test, INavQuery& Nav,
	const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Query, const FSpatialPathResult& Expected)
{
	constexpr std::size_t BatchSize = 2;
	std::array<FSpatialNavLocation, BatchSize> Destinations{Query.Origin, Query.Destinations.front()};
	FSpatialReachabilityRequest Batch = Query;
	Batch.Destinations = Destinations;
	std::array<FSpatialPathResult, BatchSize> Forward;
	std::array<FSpatialPathResult, BatchSize> Reverse;
	if (!Test.TestTrue(TEXT("A batch returns the same weighted route as a single-destination search"),
		Nav.TestReachability(Revision, Batch, Forward) == ESpatialStatus::Ready
			&& Forward[0].bIsReachable && Forward[0].Cost == 0.0 && Matches(Forward[1], Expected)))
	{
		return false;
	}
	std::swap(Destinations[0], Destinations[1]);
	return Test.TestTrue(TEXT("Reordering destinations returns identical metrics in the new order"),
		Nav.TestReachability(Revision, Batch, Reverse) == ESpatialStatus::Ready
			&& Matches(Reverse[0], Forward[1]) && Matches(Reverse[1], Forward[0]));
}

bool FSpatialNativePathProfiles::CheckBounds(FAutomationTestBase& Test, INavQuery& Nav, ARecastNavMesh& Mesh,
	const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Query)
{
	constexpr FSpatialPathResult Sentinel{123.0, true, 70.0, 13.0, ESpatialExposureCoverage::Incomplete};
	std::array<FSpatialPathResult, 1> Results{Sentinel};
	FSpatialReachabilityRequest Bounded = Query;
	Bounded.MaxSearchNodes = 1;
	if (!Test.TestTrue(TEXT("Discovery exhaustion does not modify any metric"),
		Nav.TestReachability(Revision, Bounded, Results) == ESpatialStatus::SearchBudgetExhausted
			&& Matches(Results[0], Sentinel)))
	{
		return false;
	}
	Bounded = Query;
	Bounded.Path.Profile.ExposureWeight = std::numeric_limits<float>::quiet_NaN();
	if (!Test.TestTrue(TEXT("Invalid profile does not modify outputs"), Nav.TestReachability(Revision, Bounded, Results) == ESpatialStatus::InvalidInput
		&& Matches(Results[0], Sentinel)))
	{
		return false;
	}
	Bounded = Query;
	constexpr double LowCostBudget = 1.0;
	Bounded.MaxCost = LowCostBudget;
	if (!Test.TestTrue(TEXT("A valid search below the weighted route cost returns an unreachable row"),
		Nav.TestReachability(Revision, Bounded, Results) == ESpatialStatus::Ready && Matches(Results[0], {})))
	{
		return false;
	}
	const std::uint32_t Area = Mesh.GetPolyAreaID(Query.Origin.Polygon);
	if (!Test.TestTrue(TEXT("Origin has a bounded Recast area ID"), Area < FSpatialPathProfile::AreaCount))
	{
		return false;
	}
	constexpr double Step = 0.05;
	const FSpatialNavLocation SamePolygon{{Query.Origin.Position.X + Step, Query.Origin.Position.Y, Query.Origin.Position.Z}, Query.Origin.Polygon};
	Bounded = Query;
	Bounded.Destinations = std::span{&SamePolygon, 1};
	Bounded.Path = {};
	Bounded.Path.Profile.MinFactor = 0.5F;
	Bounded.Path.Profile.AreaFactors[Area] = 0.5F;
	if (!Test.TestTrue(TEXT("Same-polygon connector reports geometric distance and area-scaled static cost"),
		Nav.TestReachability(Revision, Bounded, Results) == ESpatialStatus::Ready && Results[0].bIsReachable
			&& Results[0].Distance > 0.0 && Results[0].Cost == Results[0].Distance * 0.5
			&& Results[0].IntegratedExposure == 0.0 && Results[0].ExposureCoverage == ESpatialExposureCoverage::StaticFallback))
	{
		return false;
	}
	Bounded.Path.Profile.ForbiddenAreas = 1ULL << Area;
	return Test.TestTrue(TEXT("A forbidden native area excludes even an intra-polygon goal"),
		Nav.TestReachability(Revision, Bounded, Results) == ESpatialStatus::Ready && !Results[0].bIsReachable);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialNativePathProfileTest, "NexusAI.Spatial.Native.PathProfiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialNativePathProfileTest::RunTest(const FString&)
{
	INexusSpatialNavFactory* Factory = FSpatialNativeFactoryLookup::Find<INexusSpatialNavFactory>();
	if (!Factory)
	{
		if (FSpatialNativeFactoryLookup::AreRequired())
		{
			AddError(TEXT("Required native spatial nav factory registration is missing or ambiguous."));
			return false;
		}
		AddInfo(TEXT("Enable NexusNavQueryUnreal to run the Recast path profiles fixture."));
		return true;
	}
	FSpatialNativeWorld World;
	FIntPoint XY;
	RuntimeSupport::TShared<INavQuery> Nav;
	if (!TestTrue(TEXT("Create Recast routes around both ends of a real wall"),
		World.Start() && World.FindWallTile(XY) && Factory->Create(*World.GetWorld(), Nav) == ESpatialStatus::Ready && Nav))
	{
		return false;
	}
	const FSpatialRevision Revision{{1, World.GetTileId(XY)}, 1, 1, 1};
	FSpatialNavLease Lease;
	FSpatialNavLocation Origin;
	std::array<FSpatialNavLocation, 1> Destination;
	constexpr double ProjectionRadius = 0.8;
	if (!TestTrue(TEXT("Project opposite sides near the more exposed end of the wall"),
		Nav->AcquireTile(Revision, Lease) == ESpatialStatus::Ready
			&& Nav->Project(Revision, {{-3.5, 2.5, 0.2}, ProjectionRadius}, Origin) == ESpatialStatus::Ready
			&& Nav->Project(Revision, {{3.5, 2.5, 0.2}, ProjectionRadius}, Destination[0]) == ESpatialStatus::Ready))
	{
		return false;
	}
	constexpr double MaxCost = 1'000.0;
	FSpatialReachabilityRequest Query{Origin, Destination, MaxCost};
	std::array<FSpatialPathResult, 1> Baseline;
	std::array<FSpatialPathResult, 1> Travel;
	std::array<FSpatialPathResult, 1> Sheltered;
	if (!TestTrue(TEXT("Measure neutral and exposure-weighted paths on the same live geometry"),
		Nav->TestReachability(Revision, Query, Baseline) == ESpatialStatus::Ready
			&& FSpatialNativePathProfiles::BuildExposure(Revision, Query.Path.Exposure) == ESpatialStatus::Ready
			&& Nav->TestReachability(Revision, Query, Travel) == ESpatialStatus::Ready))
	{
		return false;
	}
	constexpr float ExposureWeight = 16.0F;
	Query.Path.Profile = FSpatialPathProfile::MinExposure(ExposureWeight);
	const ESpatialStatus ShelteredStatus = Nav->TestReachability(Revision, Query, Sheltered);
	const double RescoredTravel = Travel[0].Cost + ExposureWeight * Travel[0].IntegratedExposure;
	AddInfo(FString::Printf(TEXT("Travel %.3fm/%.3f exposure/%.3f cost (%.3f under MinExposure). MinExposure status=%u reachable=%d coverage=%u %.3fm/%.3f exposure/%.3f cost."),
		Travel[0].Distance, Travel[0].IntegratedExposure, Travel[0].Cost, RescoredTravel, static_cast<unsigned>(ShelteredStatus),
		Sheltered[0].bIsReachable, static_cast<unsigned>(Sheltered[0].ExposureCoverage),
		Sheltered[0].Distance, Sheltered[0].IntegratedExposure, Sheltered[0].Cost));
	if (!TestTrue(TEXT("The exposure profile selects a genuinely longer and less exposed route around the wall"),
		ShelteredStatus == ESpatialStatus::Ready && Baseline[0].bIsReachable && Travel[0].bIsReachable && Sheltered[0].bIsReachable
			&& Baseline[0].Cost == Travel[0].Cost && Travel[0].Cost == Travel[0].Distance
			&& Baseline[0].ExposureCoverage == ESpatialExposureCoverage::StaticFallback
			&& Travel[0].ExposureCoverage == ESpatialExposureCoverage::Complete
			&& Sheltered[0].ExposureCoverage == ESpatialExposureCoverage::Complete
			&& Sheltered[0].Distance > Travel[0].Distance && Sheltered[0].IntegratedExposure < Travel[0].IntegratedExposure
			&& Sheltered[0].Cost >= Sheltered[0].Distance && Sheltered[0].Cost < RescoredTravel))
	{
		return false;
	}
	if (!FSpatialNativePathProfiles::CheckBounds(*this, *Nav, *World.GetMesh(), Revision, Query)
		|| !FSpatialNativePathProfiles::CheckDestinationOrder(*this, *Nav, Revision, Query, Sheltered[0])
		|| !FSpatialNativePathProfiles::CheckRasterCrossings(*this, Revision))
	{
		return false;
	}
	FSpatialRevision Next = Revision;
	++Next.Collision;
	FSpatialNavLease Replacement;
	const FSpatialPathResult Before = Sheltered[0];
	return TestTrue(TEXT("A newer native revision rejects both old raster and old nav inputs without changing metrics"),
		Nav->AcquireTile(Next, Replacement) == ESpatialStatus::Ready
			&& Nav->TestReachability(Next, Query, Sheltered) == ESpatialStatus::StaleRevision
			&& Nav->TestReachability(Revision, Query, Sheltered) == ESpatialStatus::StaleRevision
			&& FSpatialNativePathProfiles::Matches(Sheltered[0], Before) && Query.Path.Exposure->GetSource() == Revision);
}
}
#endif
