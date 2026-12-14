#include "Spatial/SpatialCoverPublicationPool.h"

#include <limits>
#include <utility>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialCoverPublicationPool::Measure(const FSpatialCoverPoolConfig& Config,
	FSpatialCoverPoolPreparation& Out) noexcept
{
	using FAnchor = RuntimeSupport::TShared<FSpatialCoverTile>;
	if (Config.Slots == 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	constexpr std::size_t SlotBytes = sizeof(FAnchor) + RuntimeSupport::SharedAllocationSize<FSpatialCoverTile>();
	if (Config.Slots > RuntimeSupport::FBuffer<FAnchor>::max_size()
		|| Config.MaxReservedBytes < sizeof(FSpatialCoverPublicationPool)
		|| Config.Slots > (Config.MaxReservedBytes - sizeof(FSpatialCoverPublicationPool)) / SlotBytes)
	{
		return ESpatialStatus::Capacity;
	}
	Out = {sizeof(FSpatialCoverPublicationPool) + Config.Slots * SlotBytes, std::size_t{1} + Config.Slots};
	return ESpatialStatus::Ready;
}
bool FSpatialCoverPublicationPool::HasNonUniqueAnchors() const noexcept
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
ESpatialStatus FSpatialCoverPublicationPool::Prepare(const FSpatialCoverPoolConfig& Config) noexcept
{
	if (HasNonUniqueAnchors())
	{
		return ESpatialStatus::Busy;
	}
	FSpatialCoverPoolPreparation Preparation;
	const auto Status = Measure(Config, Preparation);
	if (Status != ESpatialStatus::Ready)
	{
		return Status;
	}
	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialCoverTile>> Candidate;
	if (!Candidate.TryResize(Config.Slots))
	{
		return ESpatialStatus::AllocationFailure;
	}
	for (auto& Anchor : Candidate)
	{
		Anchor = RuntimeSupport::TryMakeShared<FSpatialCoverTile>(FSpatialCoverTile::FConstructionToken{});
		if (!Anchor)
		{
			return ESpatialStatus::AllocationFailure;
		}
	}
	Anchors = std::move(Candidate);
	return ESpatialStatus::Ready;
}
std::size_t FSpatialCoverPublicationPool::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Anchors.capacity() * sizeof(RuntimeSupport::TShared<FSpatialCoverTile>)
		+ Anchors.size() * RuntimeSupport::SharedAllocationSize<FSpatialCoverTile>();
}
ESpatialStatus FSpatialCoverPublicationPool::Acquire(RuntimeSupport::TShared<FSpatialCoverTile>& Out) noexcept
{
	if (!IsPrepared())
	{
		return ESpatialStatus::InvalidInput;
	}
	for (auto& Anchor : Anchors)
	{
		if (Anchor.IsUnique())
		{
			Anchor->Reset();
			Out = Anchor;
			return ESpatialStatus::Ready;
		}
	}
	return ESpatialStatus::Capacity;
}
}
