#include "Spatial/SpatialTerrainTile.h"
#include "SpatialTerrainAnalysis.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace Nexus::Spatial
{
class FSpatialTerrainValidation
{
public:
	[[nodiscard]] static bool GridIsValid(const FSpatialTerrainGrid& Grid) noexcept;
	[[nodiscard]] static bool SampleIsValid(const FSpatialTerrainSample& Sample) noexcept;
};

bool FSpatialTerrainValidation::GridIsValid(const FSpatialTerrainGrid& Grid) noexcept
{
	using FLimits = FSpatialTerrainLimits;
	return Grid.Width != 0 && Grid.Height != 0
		&& std::isfinite(Grid.CellSize) && Grid.CellSize >= FLimits::MinCellSize && Grid.CellSize <= FLimits::MaxCellSize
		&& std::isfinite(Grid.HorizonRange) && Grid.HorizonRange >= Grid.CellSize
		&& Grid.HorizonRange <= FLimits::MaxHorizonMetres && Grid.HorizonRange <= Grid.CellSize * FLimits::MaxHorizonSteps
		&& std::isfinite(Grid.OriginX) && Grid.OriginX >= -FLimits::MaxCoordinate
		&& Grid.OriginX + Grid.Width * Grid.CellSize <= FLimits::MaxCoordinate
		&& std::isfinite(Grid.OriginY) && Grid.OriginY >= -FLimits::MaxCoordinate
		&& Grid.OriginY + Grid.Height * Grid.CellSize <= FLimits::MaxCoordinate;
}

bool FSpatialTerrainValidation::SampleIsValid(const FSpatialTerrainSample& Sample) noexcept
{
	return std::isfinite(Sample.Height) && std::abs(Sample.Height) <= FSpatialTerrainLimits::MaxHeight;
}

FSpatialTerrainTile::FSpatialTerrainTile(FConstructionToken) noexcept
{
}

ESpatialStatus FSpatialTerrainTile::Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
	std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_TerrainBuild);
	using FLimits = FSpatialTerrainLimits;
	if (!Revision.IsValid() || !FSpatialTerrainValidation::GridIsValid(Description))
	{
		return ESpatialStatus::InvalidInput;
	}
	const std::size_t Count = static_cast<std::size_t>(Description.Width) * Description.Height;
	constexpr std::size_t BytesPerCell = CellBytes + sizeof(FSpatialTerrainCell);
	constexpr std::size_t Overhead = HeaderBytes + sizeof(FSpatialTerrainTile);
	if (Description.Width > FLimits::MaxAxis || Description.Height > FLimits::MaxAxis
		|| Count > FLimits::MaxCells || Count > (FLimits::MaxTileBytes - Overhead) / BytesPerCell)
	{
		return ESpatialStatus::Capacity;
	}
	if (Samples.size() != Count || !std::ranges::all_of(Samples, FSpatialTerrainValidation::SampleIsValid))
	{
		return ESpatialStatus::InvalidInput;
	}
	RuntimeSupport::TShared<FSpatialTerrainTile> Candidate = RuntimeSupport::TryMakeShared<FSpatialTerrainTile>(FConstructionToken{});
	if (!Candidate || !Candidate->Cells.TryResize(Count) || !Candidate->Bytes.TryResize(HeaderBytes + Count * CellBytes))
	{
		return ESpatialStatus::AllocationFailure;
	}
	Candidate->Source = Revision;
	Candidate->Grid = Description;
	Candidate->Grid.OriginX = Description.OriginX == 0.0 ? 0.0 : Description.OriginX;
	Candidate->Grid.OriginY = Description.OriginY == 0.0 ? 0.0 : Description.OriginY;
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const FSpatialTerrainSample& Sample = Samples[Index];
		FSpatialTerrainCell& Cell = Candidate->Cells[Index];
		Cell.bHasHeight = Sample.bHasHeight;
		Cell.Height = Sample.bHasHeight && Sample.Height != 0.0 ? Sample.Height : 0.0;
	}
	FSpatialTerrainAnalysis Analysis(Candidate->Grid, {Candidate->Cells.data(), Count});
	Analysis.Evaluate();
	Candidate->Encode();
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}

const FSpatialTerrainCell* FSpatialTerrainTile::FindCell(double X, double Y) const noexcept
{
	if (!(X >= Grid.OriginX && X < Grid.OriginX + Grid.Width * Grid.CellSize
		&& Y >= Grid.OriginY && Y < Grid.OriginY + Grid.Height * Grid.CellSize))
	{
		return nullptr;
	}
	const std::size_t Column = (std::min)(static_cast<std::size_t>((X - Grid.OriginX) / Grid.CellSize),
		static_cast<std::size_t>(Grid.Width - 1));
	const std::size_t Row = (std::min)(static_cast<std::size_t>((Y - Grid.OriginY) / Grid.CellSize),
		static_cast<std::size_t>(Grid.Height - 1));
	return &Cells[Row * Grid.Width + Column];
}
}
