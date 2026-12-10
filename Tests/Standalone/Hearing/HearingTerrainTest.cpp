#include "HearingTerrainGrid.h"

#include "HearingFixtureCategories.h"
#include "Hearing/Data/Structs/HearingConfig.h"
#include "Hearing/Data/Structs/HearingPair.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"
#include "Hearing/Hearing.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace Nexus::Hearing::Tests
{
class FHearingTerrainTest
{
public:
	[[nodiscard]] static bool Run();

private:
	[[nodiscard]] static bool CheckSectors();
	[[nodiscard]] static bool CheckFractionalEdges();
	[[nodiscard]] static bool CheckFlat(double CellSizeM);
	[[nodiscard]] static bool CheckMixed();
	[[nodiscard]] static bool CheckCertBounds(const FHearingTerrainGrid& Grid, const FHearingPosition& Low);
	static constexpr double WorldExtentM = 400.0;
};

bool FHearingTerrainTest::CheckSectors()
{
	using FGrid = FHearingTerrainGrid;
	return FGrid::SelectSector(1.0, 0.0) == 0 && FGrid::SelectSector(1.0, 1.0) == 2
		&& FGrid::SelectSector(0.0, 1.0) == 4 && FGrid::SelectSector(-1.0, 0.0) == 8
		&& FGrid::SelectSector(0.0, -1.0) == 12 && FGrid::SelectSector(1.0, -1.0e-8) == 15
		&& FGrid::SelectSector(1.0, 1.0e-8) == 0;
}

bool FHearingTerrainTest::CheckFractionalEdges()
{
	constexpr FHearingTerrainConfig Config{{10.0, -3.0, 0.0}, 0.1, 0.2, 4, 2, 1, true};
	constexpr std::array<FHearingTerrainProfile, 8> Profiles{};
	FHearingTerrainGrid Grid;
	if (!Grid.Prepare(Config, Profiles, true))
	{
		return false;
	}
	const double EdgeX = Config.Origin.X + Config.CellWidthM;
	const double EdgeY = Config.Origin.Y + Config.CellDepthM;
	const FHearingPosition Boundary{EdgeX, EdgeY, 1.0};
	const FHearingTerrainCell AtBoundary = Grid.Lookup(Boundary);
	return AtBoundary.Index == 5 && Grid.Lookup({std::nextafter(EdgeX, Config.Origin.X), EdgeY, 1.0}).Index == 4
		&& Grid.Lookup({EdgeX, std::nextafter(EdgeY, Config.Origin.Y), 1.0}).Index == 1
		&& Grid.Lookup({Config.Origin.X + Config.CellWidthM * Config.CountX, EdgeY, 1.0}).Index
			   == FHearingTerrainCell::None;
}

bool FHearingTerrainTest::CheckCertBounds(const FHearingTerrainGrid& Grid, const FHearingPosition& Low)
{
	const FHearingPosition High{200.0, 100.0, 2.0};
	const FHearingTerrainCell Cell = Grid.Lookup(Low);
	return Grid.Sample(Cell, High, Low, true).Terrain.Quality == EHearingTerrainQuality::CertifiedClear
		&& Grid.Sample(Cell, {WorldExtentM, 100.0, 2.0}, Low, true).Terrain.Quality
			   == EHearingTerrainQuality::CompleteHorizon
		&& Grid.Sample(Cell, {1.0, 2.0, -1.0}, Low, true).Terrain.Quality == EHearingTerrainQuality::CompleteHorizon
		&& Grid.Sample(Cell, {Low.X, Low.Y, 3.0}, Low, true).Terrain.Quality == EHearingTerrainQuality::CompleteHorizon
		&& Grid.Sample({Cell.Generation + 1U, Cell.Index, Cell.Owner, Cell.Revision}, High, Low, true).Terrain.Quality
			   == EHearingTerrainQuality::Missing;
}

bool FHearingTerrainTest::CheckFlat(const double CellSizeM)
{
	const FHearingCount Side = static_cast<FHearingCount>(WorldExtentM / CellSizeM);
	const FHearingTerrainConfig GridConfig{{}, CellSizeM, CellSizeM, Side, Side, 1, true};
	FHearingTerrainProfile Profile;
	Profile.GroundLossCentiDb = 80;
	Profile.VegetationLossCentiDb = 50;
	const std::vector<FHearingTerrainProfile> Cells(std::size_t{Side} * Side, Profile);
	FHearingTerrainGrid Raw;
	FHearingTerrainGrid Exact;
	const FHearingPosition Listener{4.0, 2.0, 1.0};
	if (!Raw.Prepare(GridConfig, Cells, false) || !Exact.Prepare(GridConfig, Cells, true)
		|| Exact.GetStoredProfileCount() != 1 || Exact.GetStoredBytes() >= Raw.GetStoredBytes()
		|| Exact.Lookup({CellSizeM, 0.0, 0.0}).Index != 1
		|| Exact.Lookup({std::nextafter(CellSizeM, 0.0), 0.0, 0.0}).Index != 0
		|| Exact.Lookup({WorldExtentM, 0.0, 0.0}).Index != FHearingTerrainCell::None
		|| !CheckCertBounds(Exact, Listener))
	{
		return false;
	}

	FHearing Hearing;
	FHearingConfig Config;
	Config.TerrainPolicy = EHearingTerrainPolicy::RequireComplete;
	if (Hearing.Initialize(Config, FHearingFixtureCategories::Mixed) != EHearingStatus::Ok)
	{
		return false;
	}
	const FHearingSound Sound{34, FHearingFixtureCategories::Low.Id, {200.0, 100.0, 2.0}, 90.0};
	const FHearingPropagationResult Baseline =
		Hearing.EvaluatePair({Sound, Listener, Raw.Sample(Raw.Lookup(Listener), Sound.Source, Listener, false)});
	const FHearingPropagationResult Compressed =
		Hearing.EvaluatePair({Sound, Listener, Exact.Sample(Exact.Lookup(Listener), Sound.Source, Listener, false)});
	FHearingPropagationResult Certified =
		Hearing.EvaluatePair({Sound, Listener, Exact.Sample(Exact.Lookup(Listener), Sound.Source, Listener, true)});
	if (Certified.TerrainUse != EHearingTerrainUse::CertifiedClear)
	{
		return false;
	}
	Certified.TerrainUse = EHearingTerrainUse::HorizonClear;
	return Compressed == Baseline && Certified == Baseline && Baseline.Status == EHearingStatus::Ok;
}

bool FHearingTerrainTest::CheckMixed()
{
	constexpr FHearingTerrainConfig GridConfig{{}, 4.0, 4.0, 4, 1, 2, true};
	std::array<FHearingTerrainProfile, 4> Cells{};
	// The listener stands on level ground. Its +X skyline sees a distant ridge.
	Cells[0].HorizonCentiDeg[0] = 3'000;
	Cells[2].Quality = EHearingTerrainQuality::Provisional;
	Cells[3].Quality = EHearingTerrainQuality::Missing;
	FHearingTerrainGrid Exact;
	FHearingTerrainGrid Raw;
	if (!Exact.Prepare(GridConfig, Cells, true) || !Raw.Prepare(GridConfig, Cells, false))
	{
		return false;
	}
	FHearing Hearing;
	FHearingConfig Config;
	Config.TerrainPolicy = EHearingTerrainPolicy::FallbackToDistance;
	if (Hearing.Initialize(Config, FHearingFixtureCategories::Mixed) != EHearingStatus::Ok)
	{
		return false;
	}
	const FHearingSound Sound{13, FHearingFixtureCategories::High.Id, {15.0, 1.0, 1.0}, 90.0};
	for (std::size_t Index = 0; Index < Cells.size(); ++Index)
	{
		const FHearingPosition Listener{4.0 * static_cast<double>(Index) + 1.0, 1.0, 1.0};
		const FHearingPathFacts Base = Raw.Sample(Raw.Lookup(Listener), Sound.Source, Listener, false);
		const FHearingPathFacts Optimized = Exact.Sample(Exact.Lookup(Listener), Sound.Source, Listener, true);
		if (Optimized.Terrain.Quality == EHearingTerrainQuality::CertifiedClear
			|| Hearing.EvaluatePair({Sound, Listener, Base}) != Hearing.EvaluatePair({Sound, Listener, Optimized}))
		{
			return false;
		}
	}
	const FHearingPosition Listener{1.0, 1.0, 1.0};
	const FHearingPathFacts Path = Exact.Sample(Exact.Lookup(Listener), Sound.Source, Listener, true);
	return Hearing.EvaluatePair({Sound, Listener, Path}).TerrainUse == EHearingTerrainUse::HorizonBlocked;
}

bool FHearingTerrainTest::Run()
{
	constexpr std::array<double, 3> Sizes{4.0, 20.0, 100.0};
	for (const double Size : Sizes)
	{
		if (!CheckFlat(Size))
		{
			std::fprintf(stderr, "Hearing terrain flat fixture failed for %.0f m cells\n", Size);
			return false;
		}
	}
	if (!CheckSectors() || !CheckFractionalEdges() || !CheckMixed())
	{
		std::fputs("Hearing terrain sector or streamed ridge fixture failed\n", stderr);
		return false;
	}
	return true;
}
} // namespace Nexus::Hearing::Tests

int main()
{
	return Nexus::Hearing::Tests::FHearingTerrainTest::Run() ? 0 : 1;
}
