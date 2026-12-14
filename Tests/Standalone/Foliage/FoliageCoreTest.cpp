#include "Foliage/Bake/FoliageBaker.h"
#include "Foliage/Bake/FoliageCook.h"
#include "Foliage/FoliageGridMarcher.h"
#include "Foliage/FoliageSnapshot.h"
#include "AttentionAllocationProbe.h"
#include "NexusRuntimeSupport/FallibleAllocation.h"
#include "FoliageBruteForce.h"
#include "FoliageBushFixture.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <utility>

namespace Nexus::Foliage::Tests
{
class FFoliageCoreTest
{
public:
	[[nodiscard]] static bool BakeAndCook()
	{
		const std::array<FFoliageBakeSample, 5> Fit = FFoliageBushFixture::FitSamples();
		const std::array<FFoliageBakeSample, 3> Holdout = FFoliageBushFixture::HoldoutSamples();
		FFoliageBakeInput Input{FFoliageBushFixture::Profile(), Fit, Holdout, true, false, 0.02};
		FFoliageBakeResult Bake;
		if (FFoliageBaker::Fit(Input, Bake) != EFoliageBuildStatus::Ready || !Bake.bMeetsTolerance
			|| Bake.bUsedAuthoredDefault || !Near(Bake.Profile.SigmaLow, 0.4) || !Near(Bake.Profile.SigmaHigh, 1.7))
		{
			return false;
		}

		const FFoliagePlacement Placements[] = {{2, Bake.Profile.Key}, {1, Bake.Profile.Key}};
		const FFoliageTile Tiles[] = {{0, 0, true, 0.2}, {-1, 0, false, 0.3}};
		FFoliageCookedData Data;
		Data.Layout = {1.5, 5};
		if (!Data.Profiles.TryAssign(&Bake.Profile, &Bake.Profile + 1)
			|| !Data.Placements.TryAssign(std::begin(Placements), std::end(Placements))
			|| !Data.Tiles.TryAssign(std::begin(Tiles), std::end(Tiles)))
		{
			return false;
		}
		FFoliageCookedBytes First;
		FFoliageCookedBytes Second;
		if (FFoliageCook::Encode(Data, {}, First) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		std::reverse(Data.Placements.begin(), Data.Placements.end());
		std::reverse(Data.Tiles.begin(), Data.Tiles.end());
		return FFoliageCook::Encode(Data, {}, Second) == EFoliageBuildStatus::Ready && std::ranges::equal(First, Second)
			&& Faults(First);
	}

	[[nodiscard]] static bool Oracle()
	{
		const FFoliageProfile Profile = FFoliageBushFixture::Profile();
		const std::array<FFoliagePlacement, 2> Placements{{{1, Profile.Key, {}, {2.0, 1.0, 1.0}},
			{2, Profile.Key, {0.5, -0.5, 0.25}, {0.75, 1.25, 1.5},
				{{0.0, 1.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}}, 0.5}}};
		const std::array<FFoliageTile, 4> Tiles{{{-1, -1, true}, {-1, 0, true}, {0, -1, true}, {0, 0, true}}};
		FFoliageGridConfig Grid;
		Grid.TileSideCells = 2;
		const FFoliageSnapshotInput Input{7, std::span(&Profile, 1), Placements, Tiles};
		FFoliageSnapshotHandle Snapshot;
		if (FFoliageSnapshot::Build(Input, Grid, Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		return CompareOracle(*Snapshot, Input);
	}

	[[nodiscard]] static bool FallbackAndBudget()
	{
		FFoliageTile Tiles[] = {{-1, 0, true}, {0, 0, false, 0.25}};
		const FFoliageMedium Media{1, {-2.0, 0.0, -1.0}, {2.0, 2.0, 1.0}, 0.1};
		FFoliageSnapshotInput Input{11, {}, {}, Tiles, {0.1, 0.0, 0.0, std::span(&Media, 1)}};
		FFoliageSnapshotHandle Snapshot;
		if (FFoliageSnapshot::Build(Input, {}, Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		Tiles[1].RegionalSigma.reset();
		FTransmittanceQuery Query{1, 11, 0, {-2.0, 1.0, 0.0}, {2.0, 1.0, 0.0}};
		const FTransmittanceResult Ordinary = FFoliageGridMarcher::March(*Snapshot, Query);
		Query.Purpose = ETransmittancePurpose::BrightSource;
		const FTransmittanceResult Bright = FFoliageGridMarcher::March(*Snapshot, Query);
		FFoliageMarchConfig Budget;
		Budget.Budget.FieldSamples = 1;
		const FTransmittanceResult Limited = FFoliageGridMarcher::March(*Snapshot, Query, Budget);

		const FFoliageSnapshotHandle Previous = Snapshot;
		FFoliageGridConfig Small;
		Small.MaxSnapshotBytes = 1;
		if (FFoliageSnapshot::Build(Input, Small, Snapshot) != EFoliageBuildStatus::Capacity
			|| Snapshot.get() != Previous.get()
			|| FFoliageSnapshot::Build(Input, {}, Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const FTransmittanceResult Missing = FFoliageGridMarcher::March(*Snapshot, Query);
		return Ordinary.Status == ETransmittanceStatus::RegionalFallback && Near(Ordinary.OpticalDepth, 1.3)
			&& Near(Bright.OpticalDepth, 0.39) && Limited.Status == ETransmittanceStatus::Capacity
			&& Limited.OpticalDepth == 0.0 && Missing.Status == ETransmittanceStatus::Unavailable;
	}

	[[nodiscard]] static bool RepresentedSeam()
	{
		const FFoliageTile Tiles[] = {{0, 0, false, 0.2}, {1, 0, true, 0.4}};
		FFoliageGridConfig Grid;
		Grid.CellSizeMetres = 0.7;
		Grid.TileSideCells = 3;
		FFoliageSnapshotHandle Snapshot;
		if (FFoliageSnapshot::Build({1, {}, {}, Tiles}, Grid, Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		const double Face = Grid.CellSizeMetres * Grid.TileSideCells;
		const double Previous = std::nextafter(Face, 0.0);
		FTransmittanceQuery Query{1, 1, 0, {Face, 0.1, 0.0}, {Face, Grid.CellSizeMetres, 0.0}};
		FFoliageMarchConfig March;
		March.Budget.Cells = 1;
		const FTransmittanceResult Forward = FFoliageGridMarcher::March(*Snapshot, Query, March);
		std::swap(Query.From, Query.To);
		const FTransmittanceResult Reverse = FFoliageGridMarcher::March(*Snapshot, Query, March);
		Query.Tier = ETransmittanceTier::Regional;
		const FTransmittanceResult Regional = FFoliageGridMarcher::March(*Snapshot, Query, March);
		Query.Tier = ETransmittanceTier::Near;
		Query.From.X = Previous;
		Query.To.X = Previous;
		const FTransmittanceResult Adjacent = FFoliageGridMarcher::March(*Snapshot, Query, March);
		return Forward.Status == ETransmittanceStatus::Exact && Forward.Transmittance == 1.0
			&& Reverse.Status == ETransmittanceStatus::Exact && Reverse.Transmittance == 1.0
			&& Forward.Work.Cells == 1 && Reverse.Work.Cells == 1
			&& Regional.Status == ETransmittanceStatus::Exact && Near(Regional.OpticalDepth, 0.24)
			&& Adjacent.Status == ETransmittanceStatus::RegionalFallback && Near(Adjacent.OpticalDepth, 0.12);
	}

	[[nodiscard]] static bool DirectLookupPreservesCellResults()
	{
		const FFoliageProfile Profile = FFoliageBushFixture::Profile();
		const FFoliagePlacement Placement{1, Profile.Key, {-3.0, 1.0, 0.25}};
		const FFoliageTile Tile{-1, 0, true};
		const FFoliageSnapshotInput Input{1, std::span(&Profile, 1), std::span(&Placement, 1), std::span(&Tile, 1)};
		FFoliageGridConfig Grid;
		Grid.TileSideCells = 4;
		Grid.bHasFarCellAverages = true;
		FFoliageSnapshotHandle Direct;
		FFoliageSnapshotHandle Sparse;
		if (FFoliageSnapshot::Build(Input, Grid, Direct) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		Grid.MaxSnapshotBytes = Direct->GetStats().ReservedBytes - 1;
		if (FFoliageSnapshot::Build(Input, Grid, Sparse) != EFoliageBuildStatus::Ready
			|| Sparse->GetStats().ReservedBytes >= Direct->GetStats().ReservedBytes)
		{
			return false;
		}
		FTransmittanceQuery Query{1, 1, 0, {-7.0, 1.0, 0.0}, {-1.0, 1.0, 0.0}};
		for (const ETransmittanceTier Tier : {ETransmittanceTier::Near, ETransmittanceTier::Far})
		{
			Query.Tier = Tier;
			const FTransmittanceResult A = FFoliageGridMarcher::March(*Direct, Query);
			const FTransmittanceResult B = FFoliageGridMarcher::March(*Sparse, Query);
			if (A.Status != ETransmittanceStatus::Exact || A.Status != B.Status || A.OpticalDepth != B.OpticalDepth
				|| A.Transmittance != B.Transmittance || A.Work.Cells != B.Work.Cells
				|| A.Work.Intersections != B.Work.Intersections)
			{
				return false;
			}
			std::swap(Query.From, Query.To);
		}
		return true;
	}

private:
	[[nodiscard]] static bool Near(const double Actual, const double Expected) noexcept
	{
		constexpr double Tolerance = 1e-10;
		return std::abs(Actual - Expected) < Tolerance;
	}

	[[nodiscard]] static bool Faults(const FFoliageCookedBytes& Bytes)
	{
		FFoliageCookedData Decoded;
		if (FFoliageCook::Decode(Bytes, {}, Decoded) != EFoliageBuildStatus::Ready || Decoded.Placements.front().Key != 1)
		{
			return false;
		}
		FFoliageSnapshotInput SnapshotInput = FFoliageSnapshotInput::FromCooked(Decoded, 1);
		FFoliageSnapshotHandle Snapshot;
		FFoliageGridConfig Matching;
		Matching.CellSizeMetres = 1.5;
		Matching.TileSideCells = 5;
		if (FFoliageSnapshot::Build(SnapshotInput, {}, Snapshot) != EFoliageBuildStatus::InvalidInput
			|| FFoliageSnapshot::Build(SnapshotInput, Matching, Snapshot) != EFoliageBuildStatus::Ready)
		{
			return false;
		}
		FFoliageCookedBytes Corrupt;
		if (!Corrupt.TryCopy(Bytes))
		{
			return false;
		}
		Corrupt.back() ^= std::byte{1};
		if (FFoliageCook::Decode(Corrupt, {}, Decoded) != EFoliageBuildStatus::CorruptData
			|| FFoliageCook::Decode(std::span(Bytes).first(Bytes.size() - 1), {}, Decoded) != EFoliageBuildStatus::CorruptData)
		{
			return false;
		}
		if (!Corrupt.TryCopy(Bytes))
		{
			return false;
		}
		Corrupt[4] ^= std::byte{1};
		return FFoliageCook::Decode(Corrupt, {}, Decoded) == EFoliageBuildStatus::UnsupportedVersion
			&& Decoded.Placements.size() == 2;
	}

	[[nodiscard]] static bool CompareOracle(const FFoliageSnapshot& Snapshot, const FFoliageSnapshotInput& Input)
	{
		using Nexus::Attention::Tests::FAttentionAllocationProbe;
		if (!FAttentionAllocationProbe::Calibrate())
		{
			return false;
		}
		const std::size_t Before = FAttentionAllocationProbe::GetCount();
		const std::size_t BeforeFallible = RuntimeSupport::FFallibleAllocation::AllocationAttempts();
		const FFoliageVector Points[] = {{-3.5, 0.0, 0.0}, {3.5, 0.0, 0.0}, {0.0, 0.0, 0.0},
			{0.0, 0.0, -3.0}, {0.0, 0.0, 3.0}, {-3.5, -3.5, -3.5}, {3.5, 3.5, 3.5},
			{-3.5, 0.75, 0.0}, {3.5, 0.75, 0.0}, {-2.0, 0.0, 0.0}, {2.0, 0.0, 0.0}};
		for (const FFoliageVector& From : Points)
		{
			if (!CompareFrom(Snapshot, Input, From, Points))
			{
				return false;
			}
		}
		FFoliageMarchConfig Saturated;
		Saturated.Budget.Cells = 1;
		const FTransmittanceResult Limited =
			FFoliageGridMarcher::March(Snapshot, {1, Input.Revision, 0, Points[0], Points[1]}, Saturated);
		return Limited.Status == ETransmittanceStatus::Capacity && Limited.Transmittance == 0.0
			&& FAttentionAllocationProbe::GetCount() == Before
			&& RuntimeSupport::FFallibleAllocation::AllocationAttempts() == BeforeFallible;
	}

	[[nodiscard]] static bool CompareFrom(const FFoliageSnapshot& Snapshot, const FFoliageSnapshotInput& Input,
		const FFoliageVector& From, const std::span<const FFoliageVector> Points)
	{
		for (const FFoliageVector& To : Points)
		{
			const FTransmittanceQuery Query{1, Input.Revision, 0, From, To};
			const FTransmittanceResult Actual = FFoliageGridMarcher::March(Snapshot, Query);
			if (&From == &To)
			{
				if (Actual.Status != ETransmittanceStatus::InvalidInput)
				{
					return false;
				}
				continue;
			}
			const double Expected = FFoliageBruteForce::Depth(Input, Query);
			if (Actual.Status != ETransmittanceStatus::Exact || !Near(Actual.OpticalDepth, Expected))
			{
				return false;
			}
		}
		return true;
	}
};
}

int main()
{
	using Nexus::Foliage::Tests::FFoliageCoreTest;
	if (!FFoliageCoreTest::BakeAndCook())
	{
		std::cerr << "Bake/cook validation failed\n";
		return 1;
	}
	if (!FFoliageCoreTest::Oracle())
	{
		std::cerr << "Grid oracle or allocation validation failed\n";
		return 1;
	}
	if (!FFoliageCoreTest::RepresentedSeam())
	{
		std::cerr << "Half-open seam or reversed one-cell budget failed\n";
		return 1;
	}
	if (!FFoliageCoreTest::DirectLookupPreservesCellResults())
	{
		std::cerr << "Direct cell lookup or sparse byte-budget fallback failed\n";
		return 1;
	}
	if (!FFoliageCoreTest::FallbackAndBudget())
	{
		std::cerr << "Fallback or work cap validation failed\n";
		return 1;
	}
	return 0;
}
