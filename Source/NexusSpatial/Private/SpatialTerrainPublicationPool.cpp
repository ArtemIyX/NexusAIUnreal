#include "Spatial/SpatialTerrainPublicationPool.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialTerrainPublicationPool::Measure(
	const FSpatialTerrainPoolConfig& Config, FSpatialTerrainPoolPreparation& Out) noexcept
{
	if (Config.Slots == 0 || Config.MaxCells == 0 || Config.MaxCells > FSpatialTerrainLimits::MaxCells)
	{
		return ESpatialStatus::InvalidInput;
	}
	const std::size_t Budget = (std::min)(Config.MaxReservedBytes,
		static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	using FAnchor = RuntimeSupport::TShared<FSpatialTerrainTile>;
	if (Config.Slots > RuntimeSupport::FBuffer<FAnchor>::max_size()
		|| Config.MaxCells > RuntimeSupport::FBuffer<FSpatialTerrainCell>::max_size())
	{
		return ESpatialStatus::Capacity;
	}
	const std::size_t WireBytes = FSpatialTerrainTile::HeaderBytes + FSpatialTerrainTile::CellBytes * Config.MaxCells;
	if (WireBytes > RuntimeSupport::FBuffer<std::byte>::max_size())
	{
		return ESpatialStatus::Capacity;
	}
	const std::size_t PerSlot = sizeof(FAnchor) + RuntimeSupport::SharedAllocationSize<FSpatialTerrainTile>()
		+ Config.MaxCells * sizeof(FSpatialTerrainCell) + WireBytes;
	if (Budget < sizeof(FSpatialTerrainPublicationPool)
		|| Config.Slots > (Budget - sizeof(FSpatialTerrainPublicationPool)) / PerSlot
		|| Config.Slots > (std::numeric_limits<std::size_t>::max() - 1) / 3)
	{
		return ESpatialStatus::Capacity;
	}
	Out = {sizeof(FSpatialTerrainPublicationPool) + Config.Slots * PerSlot,
		1 + static_cast<std::size_t>(Config.Slots) * 3};
	return ESpatialStatus::Ready;
}

bool FSpatialTerrainPublicationPool::HasNonUniqueAnchors() const noexcept
{
	for (const auto& Anchor : Anchors)
	{
		if (!Anchor.IsUnique())
		{
			return true;
		}
	}
	return false;
}

ESpatialStatus FSpatialTerrainPublicationPool::Prepare(const FSpatialTerrainPoolConfig& Config) noexcept
{
	if (HasNonUniqueAnchors())
	{
		return ESpatialStatus::Busy;
	}
	FSpatialTerrainPoolPreparation Preparation;
	const ESpatialStatus Valid = Measure(Config, Preparation);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialTerrainTile>> Candidate;
	if (!Candidate.TryResize(Config.Slots))
	{
		return ESpatialStatus::AllocationFailure;
	}
	for (auto& Anchor : Candidate)
	{
		Anchor = RuntimeSupport::TryMakeShared<FSpatialTerrainTile>(FSpatialTerrainTile::FConstructionToken{});
		if (!Anchor || !Anchor->ReserveStorage(Config.MaxCells))
		{
			return ESpatialStatus::AllocationFailure;
		}
	}
	Anchors = std::move(Candidate);
	MaxCells = Config.MaxCells;
	bPrepared = true;
	return ESpatialStatus::Ready;
}

std::size_t FSpatialTerrainPublicationPool::GetPreparedStorageBytes() const noexcept
{
	std::size_t Bytes = sizeof(*this) + Anchors.capacity() * sizeof(RuntimeSupport::TShared<FSpatialTerrainTile>);
	for (const auto& Anchor : Anchors)
	{
		Bytes += RuntimeSupport::SharedAllocationSize<FSpatialTerrainTile>() - sizeof(FSpatialTerrainTile)
			+ Anchor->GetPreparedStorageBytes();
	}
	return Bytes;
}

ESpatialStatus FSpatialTerrainPublicationPool::Build(const FSpatialRevision& Revision, const FSpatialTerrainGrid& Grid,
	std::span<const FSpatialTerrainSample> Samples, FSpatialTerrainLease& Out) noexcept
{
	if (!bPrepared)
	{
		return ESpatialStatus::Unavailable;
	}
	std::size_t Count = 0;
	const ESpatialStatus Valid = FSpatialTerrainTile::ValidateInput(Revision, Grid, Samples, Count);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	if (Count > MaxCells)
	{
		return ESpatialStatus::Capacity;
	}
	for (auto& Anchor : Anchors)
	{
		if (Anchor.IsUnique())
		{
			Anchor->BuildInto(Revision, Grid, Samples);
			Out = Anchor;
			return ESpatialStatus::Ready;
		}
	}
	return ESpatialStatus::Capacity;
}
}
