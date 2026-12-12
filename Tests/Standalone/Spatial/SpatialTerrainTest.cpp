#include "Spatial/SpatialTerrainTile.h"
#include "NexusRuntimeSupport/AllocationFailureScope.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

using namespace Nexus::Spatial;
using Nexus::RuntimeSupport::FAllocationFailureScope;
using Nexus::RuntimeSupport::FFallibleAllocation;

class FSpatialTerrainTest
{
public:
	[[nodiscard]] static bool CheckGolden();
	[[nodiscard]] static bool CheckDirections();
	[[nodiscard]] static bool CheckValidation();

private:
	[[nodiscard]] static bool CheckTranslatedGrid();

	static constexpr FSpatialRevision Source{{9, 14}, 2, 3, 4};
	static constexpr FSpatialTerrainGrid Profile{-4.0, 0.0, 4.0, 4.0, 3, 1};
	static constexpr std::array<FSpatialTerrainSample, 3> Ridge{{{0.0, true}, {4.0, true}, {0.0, true}}};
	static constexpr std::uint16_t East = 1u << 0;
	static constexpr std::uint16_t West = 1u << 8;
};

bool FSpatialTerrainTest::CheckGolden()
{
	constexpr std::uint64_t Golden = 0x842722f3e55eb27eULL;
	constexpr std::size_t GoldenBytes = 184;
	FSpatialTerrainLease Tile;
	if (FSpatialTerrainTile::Build(Source, Profile, Ridge, Tile) != ESpatialStatus::Ready
		|| Tile->GetContentId() != Golden || Tile->GetBytes().size() != GoldenBytes || Tile->GetCells().size() != Ridge.size())
	{
		std::fprintf(stderr, "Terrain wire mismatch. Content %llu.\n",
			Tile ? static_cast<unsigned long long>(Tile->GetContentId()) : 0ULL);
		return false;
	}
	const FSpatialTerrainCell* Crest = Tile->FindCell(0.0, 0.0);
	const FSpatialTerrainCell* Shoulder = Tile->FindCell(-4.0, 0.0);
	const std::size_t Attempts = FFallibleAllocation::AllocationAttempts();
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	if (!Crest || !Shoulder || (Crest->CrestFacing & (East | West)) != (East | West)
		|| (Shoulder->MilitaryCrestFacing & West) == 0 || Crest->HorizonDegrees[0] != -45 || Shoulder->HorizonDegrees[0] != 45
		|| Crest->bHasSlope || Tile->FindCell(-4.01, 0.0) || Tile->FindCell(8.0, 0.0) || Tile->FindCell(0.0, 4.0)
		|| Tile->FindCell(0.0, NaN) || Tile->FindCell(std::numeric_limits<double>::max(), 0.0)
		|| Tile->FindCell(std::nextafter(8.0, 0.0), std::nextafter(4.0, 0.0)) != &Tile->GetCells().back()
		|| FFallibleAllocation::AllocationAttempts() != Attempts)
	{
		return false;
	}
	std::array<FSpatialTerrainSample, Ridge.size()> Equivalent = Ridge;
	Equivalent.front().Height = -0.0;
	FSpatialTerrainGrid EquivalentGrid = Profile;
	EquivalentGrid.OriginY = -0.0;
	FSpatialTerrainLease Same;
	if (FSpatialTerrainTile::Build(Source, EquivalentGrid, Equivalent, Same) != ESpatialStatus::Ready
		|| !std::ranges::equal(Tile->GetBytes(), Same->GetBytes()) || std::signbit(Same->GetGrid().OriginY)
		|| std::signbit(Same->GetCells().front().Height))
	{
		return false;
	}
	FSpatialRevision Next = Source;
	++Next.Collision;
	return FSpatialTerrainTile::Build(Next, Profile, Ridge, Same) == ESpatialStatus::Ready
		&& Same->GetContentId() != Golden && Same->GetSource() == Next && Tile->GetSource() == Source
		&& Crest->Height == 4.0 && Tile->GetContentId() == Golden;
}

bool FSpatialTerrainTest::CheckDirections()
{
	constexpr int Axis = static_cast<int>(FSpatialTerrainLimits::MaxAxis);
	constexpr double CellSize = 4.0;
	constexpr FSpatialTerrainGrid Grid{-128.0, -128.0, CellSize, 32.0, Axis, Axis};
	std::array<FSpatialTerrainSample, FSpatialTerrainLimits::MaxCells> Input;
	for (FSpatialTerrainSample& Sample : Input)
	{
		Sample = {0.0, true};
	}
	constexpr std::size_t Center = Axis / 2 * Axis + Axis / 2;
	constexpr std::size_t Hole = Center + 2;
	Input[Hole].bHasHeight = false;
	Input[Hole].Height = 75.0;
	FSpatialTerrainLease Tile;
	if (FSpatialTerrainTile::Build(Source, Grid, Input, Tile) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialTerrainCell& At = Tile->GetCells()[Center];
	const FSpatialTerrainCell& Missing = Tile->GetCells()[Hole];
	const FSpatialTerrainCell& Near = Tile->GetCells()[Hole - 1];
	const FSpatialTerrainCell& Border = Tile->GetCells()[0];
	if (!At.bHasSlope || At.SlopeDegrees != 0 || At.CrestFacing != 0 || At.MilitaryCrestFacing != 0
		|| (At.HorizonSampled & East) == 0 || (At.HorizonComplete & East) != 0
		|| (At.HorizonComplete & West) == 0 || At.HorizonDegrees[0] != 0
		|| Missing.bHasHeight || Missing.Height != 0.0 || Missing.HorizonSampled != 0 || Missing.HorizonComplete != 0
		|| Near.bHasSlope || (Near.HorizonSampled & East) != 0 || (Border.HorizonComplete & West) != 0)
	{
		return false;
	}
	constexpr FSpatialTerrainGrid Plateau{0.0, 0.0, 2.0, 8.0, 5, 1};
	const std::array<FSpatialTerrainSample, 5> EqualTops{{{0.0, true}, {4.0, true}, {4.0, true}, {3.0, true}, {0.0, true}}};
	return FSpatialTerrainTile::Build(Source, Plateau, EqualTops, Tile) == ESpatialStatus::Ready
		&& Tile->GetCells()[1].CrestFacing == 0 && Tile->GetCells()[2].CrestFacing == 0
		&& Tile->GetCells()[3].MilitaryCrestFacing == 0 && CheckTranslatedGrid();
}

bool FSpatialTerrainTest::CheckTranslatedGrid()
{
	constexpr FSpatialTerrainGrid Grid{100.0, 100.0, 0.3, 0.6, 2, 2};
	constexpr std::array<FSpatialTerrainSample, 4> Input{{{0.0, true}, {1.0, true}, {2.0, true}, {3.0, true}}};
	FSpatialTerrainLease Tile;
	if (FSpatialTerrainTile::Build(Source, Grid, Input, Tile) != ESpatialStatus::Ready)
	{
		return false;
	}
	const double Boundary = Grid.OriginX + Grid.CellSize;
	const double Lower = std::nextafter(Boundary, Grid.OriginX);
	const double Outer = Grid.OriginX + Grid.Width * Grid.CellSize;
	return Tile->FindCell(Lower, Lower) == &Tile->GetCells()[0]
		&& Tile->FindCell(Boundary, Lower) == &Tile->GetCells()[1]
		&& Tile->FindCell(Lower, Boundary) == &Tile->GetCells()[2]
		&& Tile->FindCell(Boundary, Boundary) == &Tile->GetCells()[3]
		&& Tile->FindCell(Outer, Boundary) == nullptr && Tile->FindCell(Boundary, Outer) == nullptr;
}

bool FSpatialTerrainTest::CheckValidation()
{
	FSpatialTerrainLease Tile;
	if (FSpatialTerrainTile::Build(Source, Profile, Ridge, Tile) != ESpatialStatus::Ready)
	{
		return false;
	}
	const FSpatialTerrainLease Prior = Tile;
	constexpr std::size_t AllocationSites = 3;
	for (std::size_t Site = 0; Site < AllocationSites; ++Site)
	{
		const FAllocationFailureScope Fail(Site);
		if (FSpatialTerrainTile::Build(Source, Profile, Ridge, Tile) != ESpatialStatus::AllocationFailure || Tile.get() != Prior.get())
		{
			return false;
		}
	}
	const std::size_t Attempts = FFallibleAllocation::AllocationAttempts();
	FSpatialTerrainGrid Huge = Profile;
	Huge.Width = std::numeric_limits<std::uint16_t>::max();
	Huge.Height = Huge.Width;
	FSpatialTerrainGrid BadExtent = Profile;
	BadExtent.OriginX = FSpatialTerrainLimits::MaxCoordinate;
	FSpatialTerrainGrid BadRange = Profile;
	BadRange.HorizonRange = std::numeric_limits<double>::infinity();
	FSpatialTerrainGrid BadCell = Profile;
	BadCell.CellSize = 0.0;
	std::array<FSpatialTerrainSample, Ridge.size()> NonFinite = Ridge;
	NonFinite.back().Height = std::numeric_limits<double>::quiet_NaN();
	return FSpatialTerrainTile::Build(Source, Huge, {}, Tile) == ESpatialStatus::Capacity
		&& FSpatialTerrainTile::Build(Source, Profile, std::span{Ridge}.first(2), Tile) == ESpatialStatus::InvalidInput
		&& FSpatialTerrainTile::Build(Source, BadExtent, Ridge, Tile) == ESpatialStatus::InvalidInput
		&& FSpatialTerrainTile::Build(Source, BadRange, Ridge, Tile) == ESpatialStatus::InvalidInput
		&& FSpatialTerrainTile::Build(Source, BadCell, Ridge, Tile) == ESpatialStatus::InvalidInput
		&& FSpatialTerrainTile::Build(Source, Profile, NonFinite, Tile) == ESpatialStatus::InvalidInput
		&& FSpatialTerrainTile::Build({}, Profile, Ridge, Tile) == ESpatialStatus::InvalidInput
		&& FFallibleAllocation::AllocationAttempts() == Attempts && Tile.get() == Prior.get();
}

int main()
{
	if (!FSpatialTerrainTest::CheckGolden())
	{
		std::fputs("Terrain golden, identity or cell lookup failed.\n", stderr);
		return 1;
	}
	if (!FSpatialTerrainTest::CheckDirections())
	{
		std::fputs("Terrain directions, missing data or plateaus failed.\n", stderr);
		return 1;
	}
	if (!FSpatialTerrainTest::CheckValidation())
	{
		std::fputs("Terrain validation or allocation rollback failed.\n", stderr);
		return 1;
	}
	return 0;
}
