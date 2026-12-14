#include "Spatial/INavQuery.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace Nexus::Spatial;
using Nexus::RuntimeSupport::FAllocationFailureScope;
using Nexus::RuntimeSupport::FFallibleAllocation;

class FSpatialTwoRouteNav final : public INavQuery
{
public:
	static constexpr FSpatialRevision Source{{1, 25}, 2, 1, 1};
	static constexpr FSpatialNavLocation Start{{-3.0, 0.0, 0.0}, 1};
	static constexpr FSpatialNavLocation Destination{{3.0, 0.0, 0.0}, 4};

	ESpatialStatus AcquireTile(const FSpatialRevision&, FSpatialNavLease&) noexcept override
	{
		return ESpatialStatus::Unavailable;
	}

	ESpatialStatus Project(const FSpatialRevision&, const FSpatialProjection&, FSpatialNavLocation&) noexcept override
	{
		return ESpatialStatus::Unavailable;
	}

	ESpatialStatus TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
		std::span<FSpatialPathResult> Results) noexcept override;
};

ESpatialStatus FSpatialTwoRouteNav::TestReachability(const FSpatialRevision& Revision, const FSpatialReachabilityRequest& Request,
	std::span<FSpatialPathResult> Results) noexcept
{
	const ESpatialStatus Valid = Request.Validate(Results.size(), Revision);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	if (Revision != Source)
	{
		return ESpatialStatus::StaleRevision;
	}
	if (Request.Origin.Position != Start.Position || Request.Origin.Polygon != Start.Polygon)
	{
		return ESpatialStatus::InvalidInput;
	}
	constexpr std::size_t FixtureNodes = 4;
	if (Request.MaxSearchNodes < FixtureNodes)
	{
		return ESpatialStatus::SearchBudgetExhausted;
	}

	const FSpatialPathContext& Context = Request.Path;
	constexpr double DetourY = -2.0;
	constexpr FSpatialPoint SouthWest{Start.Position.X, DetourY, 0.0};
	constexpr FSpatialPoint SouthEast{Destination.Position.X, DetourY, 0.0};
	const FSpatialPathResult Direct = Context.Measure({Start.Position, Destination.Position});
	FSpatialPathResult Detour = Context.Measure({Start.Position, SouthWest});
	Detour.Append(Context.Measure({SouthWest, SouthEast}), Context.Profile.MinFactor);
	Detour.Append(Context.Measure({SouthEast, Destination.Position}), Context.Profile.MinFactor);
	const FSpatialPathResult& Best = Direct.Cost <= Detour.Cost ? Direct : Detour;
	for (std::size_t Index = 0; Index < Request.Destinations.size(); ++Index)
	{
		const FSpatialNavLocation& Goal = Request.Destinations[Index];
		const bool bIsReachable = Goal.Position == Destination.Position && Goal.Polygon == Destination.Polygon
			&& Best.bIsReachable && Best.Cost <= Request.MaxCost;
		Results[Index] = bIsReachable ? Best : FSpatialPathResult{};
	}
	return ESpatialStatus::Ready;
}

class FSpatialPathProfileTest
{
public:
	[[nodiscard]] static bool CheckRoutes();
	[[nodiscard]] static bool CheckBoundaries();
	[[nodiscard]] static bool CheckTranslatedBoundaries();
	[[nodiscard]] static bool CheckNearCorner();
	[[nodiscard]] static bool CheckValidation();

private:
	static constexpr FSpatialRevision Source = FSpatialTwoRouteNav::Source;
	[[nodiscard]] static bool IsNear(double A, double B) { return std::abs(A - B) < 1.0e-12; }
	[[nodiscard]] static bool MatchesBothWays(const FSpatialExposureRaster& Raster, const FSpatialPathSegment& Segment,
		double Expected, ESpatialExposureCoverage ExpectedCoverage);
};

bool FSpatialPathProfileTest::CheckRoutes()
{
	constexpr FSpatialExposureGrid Grid{-4.0, -4.0, 1.0, 8, 8};
	std::array<FSpatialExposureCell, Grid.Width * Grid.Height> Cells;
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		const std::size_t X = Index % Grid.Width;
		const std::size_t Y = Index / Grid.Width;
		Cells[Index] = {Y >= 4 && X >= 2 && X < 5 ? 1.0F : 0.0F, true};
	}
	constexpr double MaxCost = 20.0;
	const std::span Goals{&FSpatialTwoRouteNav::Destination, 1};
	FSpatialReachabilityRequest Query{FSpatialTwoRouteNav::Start, Goals, MaxCost};
	FSpatialPathContext& Context = Query.Path;
	if (FSpatialExposureRaster::Build(Source, Grid, Cells, Context.Exposure) != ESpatialStatus::Ready)
	{
		return false;
	}
	const std::size_t Before = FFallibleAllocation::AllocationAttempts();
	FSpatialTwoRouteNav Fixture;
	INavQuery& Nav = Fixture;
	std::array<FSpatialPathResult, 1> Travel;
	std::array<FSpatialPathResult, 1> Sheltered;
	if (Nav.TestReachability(Source, Query, Travel) != ESpatialStatus::Ready)
	{
		return false;
	}
	constexpr float ExposureWeight = 2.0F;
	Context.Profile = FSpatialPathProfile::MinExposure(ExposureWeight);
	if (Nav.TestReachability(Source, Query, Sheltered) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialPathResult& Short = Travel.front();
	const FSpatialPathResult& Covered = Sheltered.front();
	const double RescoredTravel = Short.Cost + ExposureWeight * Short.IntegratedExposure;
	if (!Short.bIsReachable || !Covered.bIsReachable || Covered.Cost >= RescoredTravel
		|| Short.ExposureCoverage != ESpatialExposureCoverage::Complete || Covered.ExposureCoverage != ESpatialExposureCoverage::Complete
		|| Short.Distance != 6.0 || Short.Cost != 6.0 || !IsNear(Short.IntegratedExposure, 3.0)
		|| Covered.Distance != 10.0 || Covered.IntegratedExposure != 0.0 || Covered.Cost != 10.0
		|| !IsNear(RescoredTravel, 12.0) || FFallibleAllocation::AllocationAttempts() != Before)
	{
		return false;
	}
	constexpr FSpatialPathSegment Direct{FSpatialTwoRouteNav::Start.Position, FSpatialTwoRouteNav::Destination.Position};
	Context.Exposure.reset();
	Context.Profile.MinFactor = 0.5F;
	Context.Profile.AreaFactors[1] = 0.5F;
	Context.Profile.AreaFactors[2] = 2.0F;
	const FSpatialPathResult Mixed = Context.Measure({Direct.Start, Direct.End, 1, 2});
	const FSpatialPathResult Within = Context.Measure({Direct.Start, Direct.End, 1, 1});
	Context.Profile.ForbiddenAreas = 1ULL << 2;
	return Mixed.Cost == 7.5 && Within.Cost == 3.0 && Within.Cost >= Within.Distance * Context.Profile.MinFactor
		&& Mixed.IntegratedExposure == 0.0 && Mixed.ExposureCoverage == ESpatialExposureCoverage::StaticFallback
		&& !Context.Measure({Direct.Start, Direct.End, 1, 2}).bIsReachable;
}

bool FSpatialPathProfileTest::CheckBoundaries()
{
	constexpr FSpatialExposureGrid Grid{0.0, 0.0, 1.0, 2, 2};
	constexpr std::array<FSpatialExposureCell, 4> Input{{{0.0F, true}, {1.0F, true}, {0.0F, false}, {0.5F, true}}};
	FSpatialExposureLease Exposure;
	if (FSpatialExposureRaster::Build(Source, Grid, Input, Exposure) != ESpatialStatus::Ready)
	{
		return false;
	}
	ESpatialExposureCoverage Coverage = ESpatialExposureCoverage::StaticFallback;
	if (Exposure->Measure({0, 0, 0}, {2, 2, 0}, Coverage) != 0.25 || Coverage != ESpatialExposureCoverage::Complete
		|| Exposure->Measure({2, 2, 0}, {0, 0, 0}, Coverage) != 0.25 || Coverage != ESpatialExposureCoverage::Complete
		|| Exposure->Measure({1, 0, 0}, {0, 0, 0}, Coverage) != 0.0 || Coverage != ESpatialExposureCoverage::Complete
		|| Exposure->Measure({1, 0, 0}, {1, 0, 4}, Coverage) != 1.0 || Coverage != ESpatialExposureCoverage::Complete
		|| Exposure->Measure({2, 0, 0}, {2, 0, 4}, Coverage) != 1.0 || Coverage != ESpatialExposureCoverage::Incomplete
		|| Exposure->Measure({0, 1, 0}, {0, 1, 4}, Coverage) != 1.0 || Coverage != ESpatialExposureCoverage::Incomplete
		|| Exposure->Measure({-2, 0, 0}, {-2, 0, 0}, Coverage) != 0.0 || Coverage != ESpatialExposureCoverage::Complete
		|| Exposure->Measure({-1, 0, 0}, {1, 0, 0}, Coverage) != 0.5 || Coverage != ESpatialExposureCoverage::Incomplete)
	{
		return false;
	}
	const double Above = std::nextafter(1.0, 2.0);
	const double Tiny = Exposure->Measure({0, 0, 0}, {Above, 0, 0}, Coverage);
	if (!(Tiny > 0.0 && Tiny < 1.0e-12) || Coverage != ESpatialExposureCoverage::Complete)
	{
		return false;
	}
	constexpr FSpatialExposureGrid ClearGrid{-2.0, 0.0, 3.0, 1, 1};
	constexpr std::array<FSpatialExposureCell, 1> ClearCells{{{0.0F, true}}};
	if (FSpatialExposureRaster::Build(Source, ClearGrid, ClearCells, Exposure) != ESpatialStatus::Ready)
	{
		return false;
	}
	constexpr FSpatialPoint Start{-2.0, 0.0, 0.0};
	const FSpatialPoint End{Above, 0.0, 0.0};
	const double Forward = Exposure->Measure(Start, End, Coverage);
	if (!(Forward > 0.0 && Forward < 1.0e-12) || Coverage != ESpatialExposureCoverage::Incomplete)
	{
		return false;
	}
	const double Reverse = Exposure->Measure(End, Start, Coverage);
	return Forward == Reverse && Coverage == ESpatialExposureCoverage::Incomplete;
}

bool FSpatialPathProfileTest::MatchesBothWays(const FSpatialExposureRaster& Raster, const FSpatialPathSegment& Segment,
	double Expected, ESpatialExposureCoverage ExpectedCoverage)
{
	ESpatialExposureCoverage Coverage = ESpatialExposureCoverage::StaticFallback;
	return IsNear(Raster.Measure(Segment.Start, Segment.End, Coverage), Expected) && Coverage == ExpectedCoverage
		&& IsNear(Raster.Measure(Segment.End, Segment.Start, Coverage), Expected) && Coverage == ExpectedCoverage;
}

bool FSpatialPathProfileTest::CheckNearCorner()
{
	constexpr FSpatialExposureGrid Grid{-1.0, -1.0, 1.0, 3, 3};
	std::array<FSpatialExposureCell, Grid.Width * Grid.Height> Cells;
	Cells.fill({0.0F, true});
	Cells[Grid.Width].bHasExposure = false;
	FSpatialExposureLease Exposure;
	if (FSpatialExposureRaster::Build(Source, Grid, Cells, Exposure) != ESpatialStatus::Ready)
	{
		return false;
	}
	const double Above = std::nextafter(1.0, 2.0);
	constexpr FSpatialPoint Start{-1.0, -1.0, 0.0};
	const FSpatialPoint End{1.0, Above, 0.0};
	const double Expected = (Above - 1.0) / (2.0 * (Above + 1.0));
	ESpatialExposureCoverage Coverage = ESpatialExposureCoverage::StaticFallback;
	const double Forward = Exposure->Measure(Start, End, Coverage);
	if (!IsNear(Forward / Expected, 1.0) || Coverage != ESpatialExposureCoverage::Incomplete)
	{
		return false;
	}
	const double Reverse = Exposure->Measure(End, Start, Coverage);
	if (Forward != Reverse || Coverage != ESpatialExposureCoverage::Incomplete)
	{
		return false;
	}
	const double NearZero = std::nextafter(0.0, 1.0);
	if (!MatchesBothWays(*Exposure, {{0.0, -1.0, 0.0}, {NearZero, 1.0, 0.0}}, 0.0,
		ESpatialExposureCoverage::Complete))
	{
		return false;
	}
	constexpr FSpatialExposureGrid ClearGrid{0.0, 0.0, 4.0, 1, 1};
	constexpr std::array<FSpatialExposureCell, 1> ClearCells{{{0.0F, true}}};
	return FSpatialExposureRaster::Build(Source, ClearGrid, ClearCells, Exposure) == ESpatialStatus::Ready
		&& MatchesBothWays(*Exposure, {{-NearZero, 0.0, 0.0}, {3.0, 0.0, 0.0}}, 0.0, ESpatialExposureCoverage::Incomplete);
}

bool FSpatialPathProfileTest::CheckTranslatedBoundaries()
{
	using ECoverage = ESpatialExposureCoverage;
	constexpr FSpatialExposureGrid Grid{100.0, 100.0, 0.3, 2, 2};
	constexpr std::array<FSpatialExposureCell, 4> Input{{{0.125F, true}, {0.25F, true}, {0.5F, true}, {0.75F, true}}};
	FSpatialExposureLease Raster;
	if (FSpatialExposureRaster::Build(Source, Grid, Input, Raster) != ESpatialStatus::Ready)
	{
		return false;
	}
	const double Boundary = Grid.OriginX + Grid.CellSize;
	const double Outer = Grid.OriginX + Grid.CellSize * Grid.Width;
	if (!MatchesBothWays(*Raster, {{Boundary, 100.0, 0}, {Boundary, 100.0, 1}}, 0.25, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{100.0, Boundary, 0}, {100.0, Boundary, 1}}, 0.5, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{100.0, 100.0, 0}, {Boundary, 100.0, 0}}, 0.125, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{100.0, 100.0, 0}, {100.0, Boundary, 0}}, 0.125, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{Boundary, Boundary, 0}, {Outer, Boundary, 0}}, 0.75, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{Boundary, Boundary, 0}, {Boundary, Outer, 0}}, 0.75, ECoverage::Complete)
		|| !MatchesBothWays(*Raster, {{Outer, Boundary, 0}, {Outer, Boundary, 1}}, 1.0, ECoverage::Incomplete)
		|| !MatchesBothWays(*Raster, {{Boundary, Outer, 0}, {Boundary, Outer, 1}}, 1.0, ECoverage::Incomplete))
	{
		return false;
	}

	constexpr double LargeOrigin = 100'000'000.0;
	constexpr FSpatialExposureGrid Large{LargeOrigin, LargeOrigin, 1.0, 2, 2};
	if (FSpatialExposureRaster::Build(Source, Large, Input, Raster) != ESpatialStatus::Ready)
	{
		return false;
	}
	const double Internal = LargeOrigin + Large.CellSize;
	const double Below = std::nextafter(Internal, LargeOrigin);
	const double Above = std::nextafter(Internal, Internal + Large.CellSize);
	return MatchesBothWays(*Raster, {{Below, LargeOrigin, 0}, {Internal, LargeOrigin, 0}}, 0.125, ECoverage::Complete)
		&& MatchesBothWays(*Raster, {{LargeOrigin, Below, 0}, {LargeOrigin, Internal, 0}}, 0.125, ECoverage::Complete)
		&& MatchesBothWays(*Raster, {{Internal, LargeOrigin, 0}, {Above, LargeOrigin, 0}}, 0.25, ECoverage::Complete)
		&& MatchesBothWays(*Raster, {{LargeOrigin, Internal, 0}, {LargeOrigin, Above, 0}}, 0.5, ECoverage::Complete);
}

bool FSpatialPathProfileTest::CheckValidation()
{
	constexpr FSpatialExposureGrid Grid{0.0, 0.0, 1.0, 1, 1};
	std::array<FSpatialExposureCell, 1> Input{{{0.5F, true}}};
	FSpatialExposureLease Raster;
	if (FSpatialExposureRaster::Build(Source, Grid, Input, Raster) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialExposureLease Prior = Raster;
	for (std::size_t Site = 0; Site < 2; ++Site)
	{
		const FAllocationFailureScope Failure(Site);
		if (FSpatialExposureRaster::Build(Source, Grid, Input, Raster) != ESpatialStatus::AllocationFailure || Raster.get() != Prior.get())
		{
			return false;
		}
	}
	constexpr std::array Goals{FSpatialNavLocation{{1.0, 0.0, 0.0}, 2}};
	FSpatialReachabilityRequest Query{{{0.0, 0.0, 0.0}, 1}, Goals, 100.0};
	Query.Path.Exposure = Raster;
	FSpatialRevision Next = Source;
	++Next.Collision;
	if (Query.Validate(1, Source) != ESpatialStatus::Ready || Query.Validate(1, Next) != ESpatialStatus::StaleRevision)
	{
		return false;
	}
	Query.Path.Profile.AreaFactors.back() = 0.5F;
	if (Query.Validate(1, Source) != ESpatialStatus::InvalidInput)
	{
		return false;
	}
	Query.Path.Profile.MinFactor = 0.5F;
	Query.Path.Profile.ExposureWeight = std::numeric_limits<float>::quiet_NaN();
	Input.back().Exposure = std::numeric_limits<float>::infinity();
	FSpatialExposureGrid Huge = Grid;
	Huge.Width = std::numeric_limits<std::uint16_t>::max();
	const std::size_t Before = FFallibleAllocation::AllocationAttempts();
	return Query.Validate(1, Source) == ESpatialStatus::InvalidInput
		&& FSpatialExposureRaster::Build(Source, Grid, Input, Raster) == ESpatialStatus::InvalidInput
		&& FSpatialExposureRaster::Build(Source, Huge, {}, Raster) == ESpatialStatus::Capacity
		&& FFallibleAllocation::AllocationAttempts() == Before && Raster.get() == Prior.get();
}

int main()
{
	if (!FSpatialPathProfileTest::CheckRoutes())
	{
		std::fputs("Path profile route tradeoff or area costs failed.\n", stderr);
		return 1;
	}
	if (!FSpatialPathProfileTest::CheckBoundaries() || !FSpatialPathProfileTest::CheckTranslatedBoundaries()
		|| !FSpatialPathProfileTest::CheckNearCorner())
	{
		std::fputs("Exposure raster segment coverage failed.\n", stderr);
		return 1;
	}
	if (!FSpatialPathProfileTest::CheckValidation())
	{
		std::fputs("Exposure validation, source fence or allocation rollback failed.\n", stderr);
		return 1;
	}
	return 0;
}
