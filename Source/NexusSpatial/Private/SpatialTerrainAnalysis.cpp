#include "SpatialTerrainAnalysis.h"
#include "SpatialTerrainDirection.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Spatial
{
FSpatialTerrainAnalysis::FSpatialTerrainAnalysis(const FSpatialTerrainGrid& InGrid, std::span<FSpatialTerrainCell> InCells) noexcept
	: Grid(InGrid), Cells(InCells)
{
}

FSpatialTerrainCell* FSpatialTerrainAnalysis::Find(int X, int Y) const noexcept
{
	if (X < 0 || Y < 0 || X >= Grid.Width || Y >= Grid.Height)
	{
		return nullptr;
	}
	FSpatialTerrainCell& Cell = Cells[static_cast<std::size_t>(Y) * Grid.Width + static_cast<std::size_t>(X)];
	return Cell.bHasHeight ? &Cell : nullptr;
}

void FSpatialTerrainAnalysis::Evaluate() noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_TerrainEvaluate);
	for (int Y = 0; Y < Grid.Height; ++Y)
	{
		for (int X = 0; X < Grid.Width; ++X)
		{
			FSpatialTerrainCell* Cell = Find(X, Y);
			if (!Cell)
			{
				continue;
			}
			MeasureSlope(*Cell, X, Y);
			for (std::size_t Direction = 0; Direction < FSpatialTerrainLimits::Directions; ++Direction)
			{
				MeasureHorizon(*Cell, X, Y, Direction);
				MarkCrest(*Cell, X, Y, Direction);
			}
		}
	}
}

void FSpatialTerrainAnalysis::MeasureSlope(FSpatialTerrainCell& Cell, int X, int Y) const noexcept
{
	const FSpatialTerrainCell* West = Find(X - 1, Y);
	const FSpatialTerrainCell* East = Find(X + 1, Y);
	const FSpatialTerrainCell* MinusY = Find(X, Y - 1);
	const FSpatialTerrainCell* PlusY = Find(X, Y + 1);
	if (!West || !East || !MinusY || !PlusY)
	{
		return;
	}
	const double Dx = East->Height - West->Height;
	const double Dy = PlusY->Height - MinusY->Height;
	const double Span = 2.0 * Grid.CellSize;
	Cell.SlopeDegrees = Quantize((Dx * Dx + Dy * Dy) / (Span * Span));
	Cell.bHasSlope = true;
}

void FSpatialTerrainAnalysis::MeasureHorizon(FSpatialTerrainCell& Cell, int X, int Y, std::size_t Direction) const noexcept
{
	const FSpatialTerrainDirection& Bearing = FSpatialTerrainDirection::All[Direction];
	const double CellSquared = Grid.CellSize * Grid.CellSize;
	const double RangeSquared = Grid.HorizonRange * Grid.HorizonRange;
	const std::uint16_t Mask = static_cast<std::uint16_t>(1u << Direction);
	bool bHasSample = false;
	bool bIsComplete = true;
	double Horizon = 0.0;
	for (int Step = 1; Step <= static_cast<int>(FSpatialTerrainLimits::MaxHorizonSteps); ++Step)
	{
		const int Dx = FSpatialTerrainDirection::Offset(Bearing.X, Step);
		const int Dy = FSpatialTerrainDirection::Offset(Bearing.Y, Step);
		const double RunSquared = (Dx * Dx + Dy * Dy) * CellSquared;
		if (RunSquared > RangeSquared)
		{
			break;
		}
		const FSpatialTerrainCell* Other = Find(X + Dx, Y + Dy);
		if (!Other)
		{
			bIsComplete = false;
			break;
		}
		const double Rise = Other->Height - Cell.Height;
		const double SignedSquaredSlope = (Rise * std::abs(Rise)) / RunSquared;
		Horizon = bHasSample ? (std::max)(Horizon, SignedSquaredSlope) : SignedSquaredSlope;
		bHasSample = true;
	}
	if (!bHasSample)
	{
		return;
	}
	Cell.HorizonSampled |= Mask;
	if (bIsComplete)
	{
		Cell.HorizonComplete |= Mask;
	}
	const int Degrees = Quantize(std::abs(Horizon));
	Cell.HorizonDegrees[Direction] = static_cast<std::int8_t>(Horizon < 0.0 ? -Degrees : Degrees);
}

void FSpatialTerrainAnalysis::MarkCrest(FSpatialTerrainCell& Cell, int X, int Y, std::size_t Direction) const noexcept
{
	const FSpatialTerrainDirection& Bearing = FSpatialTerrainDirection::All[Direction];
	const int Dx = FSpatialTerrainDirection::Offset(Bearing.X, 1);
	const int Dy = FSpatialTerrainDirection::Offset(Bearing.Y, 1);
	const FSpatialTerrainCell* Before = Find(X - Dx, Y - Dy);
	const FSpatialTerrainCell* After = Find(X + Dx, Y + Dy);
	if (Before && After && Cell.Height > Before->Height && Cell.Height > After->Height)
	{
		Cell.CrestFacing |= static_cast<std::uint16_t>(1u << Direction);
		MarkMilitaryCrest(Cell, X, Y, Direction);
	}
}

void FSpatialTerrainAnalysis::MarkMilitaryCrest(const FSpatialTerrainCell& Crest, int X, int Y, std::size_t Direction) const noexcept
{
	constexpr int SurfaceSteps = 3;
	const FSpatialTerrainDirection& Bearing = FSpatialTerrainDirection::All[Direction];
	const std::uint16_t Mask = static_cast<std::uint16_t>(1u << Direction);
	double PreviousHeight = Crest.Height;
	for (int Step = 1; Step <= SurfaceSteps; ++Step)
	{
		const int Dx = FSpatialTerrainDirection::Offset(Bearing.X, Step);
		const int Dy = FSpatialTerrainDirection::Offset(Bearing.Y, Step);
		FSpatialTerrainCell* Other = Find(X + Dx, Y + Dy);
		if (!Other || Other->Height >= PreviousHeight)
		{
			return;
		}
		Other->MilitaryCrestFacing |= Mask;
		PreviousHeight = Other->Height;
	}
}
}
