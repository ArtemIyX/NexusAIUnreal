#include "Spatial/SpatialTerrainTile.h"
#include "SpatialGridAxis.h"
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

ESpatialStatus FSpatialTerrainTile::ValidateInput(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
	std::span<const FSpatialTerrainSample> Samples, std::size_t& OutCount) noexcept
{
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
	OutCount = Count;
	return ESpatialStatus::Ready;
}

bool FSpatialTerrainTile::ReserveStorage(std::size_t Count) noexcept
{
	return Cells.TryReserve(Count) && Bytes.TryReserve(HeaderBytes + Count * CellBytes);
}

void FSpatialTerrainTile::BuildInto(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
	std::span<const FSpatialTerrainSample> Samples) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_TerrainBuild);
	const std::size_t Count = Samples.size();
	Cells.resize(Count);
	Bytes.resize(HeaderBytes + Count * CellBytes);
	Source = Revision;
	Grid = Description;
	Grid.OriginX = Description.OriginX == 0.0 ? 0.0 : Description.OriginX;
	Grid.OriginY = Description.OriginY == 0.0 ? 0.0 : Description.OriginY;
	// Analysis writes neighboring crest masks; every retained cell must start with clean derived state.
	std::fill(Cells.begin(), Cells.end(), FSpatialTerrainCell{});
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		const FSpatialTerrainSample& Sample = Samples[Index];
		FSpatialTerrainCell& Cell = Cells[Index];
		Cell.bHasHeight = Sample.bHasHeight;
		Cell.Height = Sample.bHasHeight && Sample.Height != 0.0 ? Sample.Height : 0.0;
	}
	FSpatialTerrainAnalysis Analysis(Grid, {Cells.data(), Count});
	Analysis.Evaluate();
	Encode();
}

std::size_t FSpatialTerrainTile::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Cells.capacity() * sizeof(FSpatialTerrainCell) + Bytes.capacity();
}

ESpatialStatus FSpatialTerrainTile::Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Description,
	std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept
{
	std::size_t Count = 0;
	const ESpatialStatus Valid = ValidateInput(Revision, Description, Samples, Count);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	RuntimeSupport::TShared<FSpatialTerrainTile> Candidate = RuntimeSupport::TryMakeShared<FSpatialTerrainTile>(FConstructionToken{});
	if (!Candidate || !Candidate->ReserveStorage(Count))
	{
		return ESpatialStatus::AllocationFailure;
	}
	Candidate->BuildInto(Revision, Description, Samples);
	Out = std::move(Candidate);
	return ESpatialStatus::Ready;
}

const FSpatialTerrainCell* FSpatialTerrainTile::FindCell(double X, double Y) const noexcept
{
	const std::size_t Column = FSpatialGridAxis{Grid.OriginX, Grid.CellSize, Grid.Width}.Find(X);
	const std::size_t Row = FSpatialGridAxis{Grid.OriginY, Grid.CellSize, Grid.Height}.Find(Y);
	return Column < Grid.Width && Row < Grid.Height ? &Cells[Row * Grid.Width + Column] : nullptr;
}
}
