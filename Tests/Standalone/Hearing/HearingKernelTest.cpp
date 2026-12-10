#include "HearingFixtureCategories.h"

#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Hearing.h"
#include "Hearing/HearingCategoryRef.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <random>

namespace Nexus::Hearing::Tests
{
class FHearingKernelTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EStatus = EHearingStatus;
	using ETerrain = EHearingTerrainUse;

	static constexpr FHearingCategory Ideal{4, EHearingBand::Low, 1'000.0};
	static constexpr double NominalDb = 90.0;
	static constexpr double DecibelsPerDoubling = 6.020599913279624;
	static constexpr double ToleranceDb = 1.0e-10;

	[[nodiscard]] static FHearingPair MakePair(const FHearingPosition& Position, FHearingTimeUs Emission = 0);
	[[nodiscard]] static bool CheckAnalytic();
	[[nodiscard]] static bool CheckTime();
	[[nodiscard]] static bool CheckBatch();
	[[nodiscard]] static bool CheckPreparation();
	[[nodiscard]] static bool CheckOracle();
	[[nodiscard]] static bool CheckTerrain();
	[[nodiscard]] static FHearingPropagationResult Oracle(const FHearingPair& Pair, const FHearingCategory& Category);
	[[nodiscard]] static bool Check(const char* Name, bool bIsPass);
};

FHearingPair FHearingKernelTest::MakePair(const FHearingPosition& Position, const FHearingTimeUs Emission)
{
	return {{Emission, Ideal.Id, Position, NominalDb}, {}, {}};
}

bool FHearingKernelTest::CheckAnalytic()
{
	FHearing Hearing;
	constexpr std::array<FHearingCategory, 1> Table{Ideal};
	if (Hearing.Initialize({}, Table) != EStatus::Ok)
	{
		return false;
	}
	const FHearingPropagationResult Zero = Hearing.EvaluatePair(MakePair({}, 11));
	const FHearingPropagationResult Near = Hearing.EvaluatePair(MakePair({0.25, 0.0, 0.0}));
	const FHearingPropagationResult Double = Hearing.EvaluatePair(MakePair({2.0, 0.0, 0.0}));
	const FHearingPropagationResult Second = Hearing.EvaluatePair(MakePair({0.0, 343.0, 0.0}, 11));
	const double Outside = std::nextafter(Ideal.MaxRangeM, (std::numeric_limits<double>::infinity)());
	return Zero == FHearingPropagationResult{EStatus::Ok, ETerrain::Flat, 11, NominalDb, EHearingBand::Low}
		&& Near.Status == EStatus::Ok && Near.ReceivedDb == NominalDb && Near.ArrivalUs == 729
		&& Double.Status == EStatus::Ok && std::abs(Double.ReceivedDb - (NominalDb - DecibelsPerDoubling)) < ToleranceDb
		&& Second.Status == EStatus::Ok && Second.ArrivalUs == 1'000'011
		&& Hearing.EvaluatePair(MakePair({Ideal.MaxRangeM, 0.0, 0.0})).Status == EStatus::Ok
		&& Hearing.EvaluatePair(MakePair({Outside, 0.0, 0.0})).Status == EStatus::OutOfRange;
}

bool FHearingKernelTest::CheckTime()
{
	FHearing Hearing;
	constexpr FHearingTimeUs Last = (std::numeric_limits<FHearingTimeUs>::max)();
	constexpr double OnePastTimeDistance = 0x1p64 * 343.0 / 1'000'000.0;
	constexpr std::array<FHearingCategory, 1> Table{{{Ideal.Id, Ideal.Band, OnePastTimeDistance * 2.0}}};
	FHearingConfig Config;
	Config.MaxAbsCoordinateM = Table.front().MaxRangeM;
	if (Hearing.Initialize(Config, Table) != EStatus::Ok)
	{
		return false;
	}
	const FHearingPropagationResult Zero = Hearing.EvaluatePair(MakePair({}, Last));
	const FHearingPropagationResult Fits = Hearing.EvaluatePair(MakePair({343.0, 0.0, 0.0}, Last - 1'000'000));
	const FHearingPropagationResult Fails = Hearing.EvaluatePair(MakePair({343.0, 0.0, 0.0}, Last - 999'999));
	const FHearingPropagationResult FullDelay = Hearing.EvaluatePair(MakePair({OnePastTimeDistance, 0.0, 0.0}));
	const FHearingPropagationResult Tiny = Hearing.EvaluatePair(MakePair({1.0e-200, 0.0, 0.0}));
	return Zero.Status == EStatus::Ok && Zero.ArrivalUs == Last && Fits.Status == EStatus::Ok && Fits.ArrivalUs == Last
		&& Fails.Status == EStatus::TimeOverflow && Fails.ArrivalUs == 0 && FullDelay.Status == EStatus::TimeOverflow
		&& Tiny.Status == EStatus::Ok && Tiny.ArrivalUs == 1;
}

bool FHearingKernelTest::CheckBatch()
{
	FHearing Hearing;
	FHearingConfig Config;
	Config.MaxPairs = 2;
	constexpr std::array<FHearingCategory, 1> Table{Ideal};
	std::array<FHearingPair, 3> Pairs{MakePair({343.0, 0.0, 0.0}), MakePair({}), MakePair({})};
	Pairs[1].Sound.Category = 6;
	constexpr FHearingPropagationResult Sentinel{
		EStatus::TimeOverflow, ETerrain::Provisional, 42, -94.0, EHearingBand::High};
	std::array<FHearingPropagationResult, 3> Output{Sentinel, Sentinel, Sentinel};
	const std::array<FHearingPropagationResult, 3> Before = Output;
	const std::span<const FHearingPair> PairView(Pairs);
	const std::span<FHearingPropagationResult> OutputView(Output);
	if (Hearing.EvaluateBatch(Pairs, Output) != EStatus::Uninitialized || Output != Before
		|| Hearing.Initialize(Config, Table) != EStatus::Ok
		|| Hearing.EvaluateBatch(Pairs, Output) != EStatus::PairLimit || Output != Before
		|| Hearing.EvaluateBatch(PairView.first(2), OutputView.first(1)) != EStatus::OutputTooSmall || Output != Before
		|| Hearing.EvaluateBatch({}, Output) != EStatus::Ok || Output != Before
		|| Hearing.EvaluateBatch(PairView.first(2), Output) != EStatus::Ok)
	{
		return false;
	}
	return Output[0] == Hearing.EvaluatePair(Pairs[0]) && Output[1].Status == EStatus::UnknownCategory
		&& Output[1].ReceivedDb == 0.0 && Output[2] == Sentinel;
}

bool FHearingKernelTest::CheckPreparation()
{
	FHearing Hearing;
	FHearing Other;
	std::array<FHearingCategory, 1> Editable{Ideal};
	constexpr std::array<FHearingCategory, 2> Duplicate{Ideal, Ideal};
	FHearingCategoryRef Ref;
	FHearingPair Pair = MakePair({343.0, 0.0, 0.0});
	if (Hearing.Initialize({}, Editable) != EStatus::Ok || Other.Initialize({}, Editable) != EStatus::Ok
		|| Hearing.ResolveCategory(Ideal.Id, Ref) != EStatus::Ok)
	{
		return false;
	}
	Editable.front().Id = 0;
	if (Hearing.Initialize({}, Duplicate) != EStatus::InvalidConfig
		|| Hearing.Initialize({}, Editable) != EStatus::InvalidConfig
		|| Hearing.EvaluateResolvedPair(Ref, Pair).Status != EStatus::Ok
		|| Other.EvaluateResolvedPair(Ref, Pair).Status != EStatus::StaleCategory)
	{
		return false;
	}
	Pair.Path.GroundLossDb = (std::numeric_limits<double>::quiet_NaN)();
	if (Hearing.EvaluatePair(Pair).Status != EStatus::InvalidInput)
	{
		return false;
	}
	Pair.Path.GroundLossDb = 0.0;
	Pair.Sound.Source.Z = (std::numeric_limits<double>::infinity)();
	if (Hearing.EvaluatePair(Pair).Status != EStatus::InvalidInput)
	{
		return false;
	}
	Editable.front() = Ideal;
	return Hearing.Initialize({}, Editable) == EStatus::Ok
		&& Hearing.EvaluateResolvedPair(Ref, MakePair({})).Status == EStatus::StaleCategory;
}

FHearingPropagationResult FHearingKernelTest::Oracle(const FHearingPair& Pair, const FHearingCategory& Category)
{
	const long double X = static_cast<long double>(Pair.Sound.Source.X) - Pair.Listener.X;
	const long double Y = static_cast<long double>(Pair.Sound.Source.Y) - Pair.Listener.Y;
	const long double Z = static_cast<long double>(Pair.Sound.Source.Z) - Pair.Listener.Z;
	const long double Radius = std::hypot(X, Y, Z);
	if (Radius > Category.MaxRangeM)
	{
		return {EStatus::OutOfRange};
	}
	const long double Db = Pair.Sound.SourceDbAtReference
						 - std::log((std::max)(Radius, 1.0L)) * (20.0L / std::log(10.0L))
						 - (Category.AbsorptionDbPerM * Radius + Pair.Path.GroundLossDb + Pair.Path.VegetationLossDb);
	const FHearingTimeUs Arrival =
		Pair.Sound.EmissionUs + static_cast<FHearingTimeUs>(std::ceil(Radius / 343.0L * 1'000'000.0L));
	return {EStatus::Ok, ETerrain::Flat, Arrival, static_cast<double>(Db), Category.Band};
}

bool FHearingKernelTest::CheckOracle()
{
	constexpr std::uint32_t Seed = 0xD6B2U;
	constexpr std::uint32_t Samples = 4'096;
	constexpr std::uint32_t PositionLattice = 2'001;
	std::mt19937 Random(Seed);
	FHearing Hearing;
	if (Hearing.Initialize({}, FHearingFixtureCategories::Mixed) != EStatus::Ok)
	{
		return false;
	}
	for (std::uint32_t Index = 0; Index < Samples; ++Index)
	{
		const FHearingCategory& Category =
			FHearingFixtureCategories::Mixed[Index % FHearingFixtureCategories::Mixed.size()];
		const FHearingPosition Position{static_cast<double>(Random() % PositionLattice) / 8.0,
			static_cast<double>(Random() % PositionLattice) / 8.0,
			static_cast<double>(Random() % PositionLattice) / 8.0};
		FHearingPair Pair = MakePair(Position, Index * 10U);
		Pair.Sound.Category = Category.Id;
		Pair.Path.GroundLossDb = 4.0;
		Pair.Path.VegetationLossDb = 7.0;
		const FHearingPropagationResult Want = Oracle(Pair, Category);
		const FHearingPropagationResult Got = Hearing.EvaluatePair(Pair);
		if (Got.Status != Want.Status || Got.ArrivalUs != Want.ArrivalUs || Got.TerrainUse != Want.TerrainUse
			|| Got.Band != Want.Band || !(std::abs(Got.ReceivedDb - Want.ReceivedDb) <= ToleranceDb))
		{
			std::fprintf(stderr, "Hearing oracle mismatch seed=%u sample=%u\n", Seed, Index);
			return false;
		}
	}
	return true;
}

bool FHearingKernelTest::CheckTerrain()
{
	constexpr FHearingCategory Category{Ideal.Id, EHearingBand::High, Ideal.MaxRangeM, 0.02, 15.0};
	constexpr std::array<FHearingCategory, 1> Table{Category};
	FHearing Hearing;
	FHearingConfig Config;
	Config.TerrainPolicy = EHearingTerrainPolicy::RequireComplete;
	if (Hearing.Initialize(Config, Table) != EStatus::Ok)
	{
		return false;
	}
	FHearingPair Pair = MakePair({100.0, 0.0, 0.0});
	Pair.Path.GroundLossDb = 1.0;
	Pair.Path.VegetationLossDb = 2.0;
	Pair.Path.Terrain = {EHearingTerrainQuality::CompleteHorizon, 5.0, 5.0};
	const FHearingPropagationResult Equal = Hearing.EvaluatePair(Pair);
	Pair.Path.Terrain.HorizonElevationDeg = 6.0;
	const FHearingPropagationResult Blocked = Hearing.EvaluatePair(Pair);
	Pair.Path.Terrain = {EHearingTerrainQuality::CertifiedClear, 5.0, 5.0};
	const FHearingPropagationResult Certified = Hearing.EvaluatePair(Pair);
	Pair.Path.Terrain.Quality = EHearingTerrainQuality::Provisional;
	const FHearingPropagationResult Provisional = Hearing.EvaluatePair(Pair);
	Pair.Path.Terrain.Quality = EHearingTerrainQuality::Missing;
	const FHearingPropagationResult Missing = Hearing.EvaluatePair(Pair);
	const FHearingPropagationResult Vertical = Hearing.EvaluatePair(MakePair({0.0, 0.0, 100.0}));
	Config.TerrainPolicy = EHearingTerrainPolicy::FallbackToDistance;
	if (Hearing.Initialize(Config, Table) != EStatus::Ok)
	{
		return false;
	}
	const FHearingPropagationResult Fallback = Hearing.EvaluatePair(Pair);
	Pair.Path.Terrain.Quality = EHearingTerrainQuality::Provisional;
	const FHearingPropagationResult ProvisionalFallback = Hearing.EvaluatePair(Pair);
	return Equal == FHearingPropagationResult{EStatus::Ok, ETerrain::HorizonClear, 291'546, 45.0, EHearingBand::High}
		&& Blocked
			   == FHearingPropagationResult{EStatus::Ok, ETerrain::HorizonBlocked, 291'546, 30.0, EHearingBand::High}
		&& Certified
			   == FHearingPropagationResult{EStatus::Ok, ETerrain::CertifiedClear, 291'546, 45.0, EHearingBand::High}
		&& Provisional.Status == EStatus::MissingTerrain && Provisional.TerrainUse == ETerrain::Provisional
		&& Missing.Status == EStatus::MissingTerrain && Missing.TerrainUse == ETerrain::Missing
		&& Vertical.Status == EStatus::Ok && Vertical.TerrainUse == ETerrain::Vertical && Fallback.Status == EStatus::Ok
		&& Fallback.TerrainUse == ETerrain::MissingFallback && Fallback.ReceivedDb == 45.0
		&& ProvisionalFallback.Status == EStatus::Ok && ProvisionalFallback.TerrainUse == ETerrain::ProvisionalFallback;
}

bool FHearingKernelTest::Check(const char* const Name, const bool bIsPass)
{
	if (!bIsPass)
	{
		std::fprintf(stderr, "Hearing kernel fixture failed: %s\n", Name);
	}
	return bIsPass;
}

bool FHearingKernelTest::Run()
{
	const bool bIsAnalytic = Check("analytic and range", CheckAnalytic());
	const bool bIsTime = Check("timestamp boundaries", CheckTime());
	const bool bIsBatch = Check("atomic request capacity", CheckBatch());
	const bool bIsPreparation = Check("transactional immutable preparation", CheckPreparation());
	const bool bIsOracle = Check("randomized independent oracle", CheckOracle());
	const bool bIsTerrain = Check("terrain quality and diffraction", CheckTerrain());
	return bIsAnalytic && bIsTime && bIsBatch && bIsPreparation && bIsOracle && bIsTerrain;
}
} // namespace Nexus::Hearing::Tests

int main()
{
	return Nexus::Hearing::Tests::FHearingKernelTest::Run() ? 0 : 1;
}
