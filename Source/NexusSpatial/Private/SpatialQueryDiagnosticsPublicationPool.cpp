#include "Spatial/SpatialQueryDiagnosticsPublicationPool.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::Spatial
{
ESpatialStatus FSpatialQueryDiagnosticsPublicationPool::Measure(const FSpatialQueryDiagnosticsPoolConfig& Config,
	FSpatialQueryDiagnosticsPoolPreparation& Out) noexcept
{
	if (Config.Slots == 0)
	{
		return ESpatialStatus::InvalidInput;
	}
	using FAnchor = RuntimeSupport::TShared<FSpatialQueryDiagnostics>;
	const std::size_t Budget = (std::min)(Config.MaxReservedBytes,
		static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max()));
	constexpr std::size_t PerSlot = sizeof(FAnchor) + RuntimeSupport::SharedAllocationSize<FSpatialQueryDiagnostics>();
	if (Config.Slots > RuntimeSupport::FBuffer<FAnchor>::max_size()
		|| Budget < sizeof(FSpatialQueryDiagnosticsPublicationPool)
		|| Config.Slots > (Budget - sizeof(FSpatialQueryDiagnosticsPublicationPool)) / PerSlot
		|| static_cast<std::size_t>(Config.Slots) == std::numeric_limits<std::size_t>::max())
	{
		return ESpatialStatus::Capacity;
	}
	Out = {sizeof(FSpatialQueryDiagnosticsPublicationPool) + static_cast<std::size_t>(Config.Slots) * PerSlot,
		1 + static_cast<std::size_t>(Config.Slots)};
	return ESpatialStatus::Ready;
}

bool FSpatialQueryDiagnosticsPublicationPool::HasNonUniqueAnchors() const noexcept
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

ESpatialStatus FSpatialQueryDiagnosticsPublicationPool::Prepare(const FSpatialQueryDiagnosticsPoolConfig& Config) noexcept
{
	if (HasNonUniqueAnchors())
	{
		return ESpatialStatus::Busy;
	}
	FSpatialQueryDiagnosticsPoolPreparation Preparation;
	const ESpatialStatus Valid = Measure(Config, Preparation);
	if (Valid != ESpatialStatus::Ready)
	{
		return Valid;
	}
	RuntimeSupport::FBuffer<RuntimeSupport::TShared<FSpatialQueryDiagnostics>> Candidate;
	if (!Candidate.TryResize(Config.Slots))
	{
		return ESpatialStatus::AllocationFailure;
	}
	for (auto& Anchor : Candidate)
	{
		Anchor = RuntimeSupport::TryMakeShared<FSpatialQueryDiagnostics>();
		if (!Anchor)
		{
			return ESpatialStatus::AllocationFailure;
		}
	}
	Anchors = std::move(Candidate);
	bPrepared = true;
	return ESpatialStatus::Ready;
}

std::size_t FSpatialQueryDiagnosticsPublicationPool::GetPreparedStorageBytes() const noexcept
{
	return sizeof(*this) + Anchors.capacity() * sizeof(RuntimeSupport::TShared<FSpatialQueryDiagnostics>)
		+ Anchors.size() * RuntimeSupport::SharedAllocationSize<FSpatialQueryDiagnostics>();
}

ESpatialStatus FSpatialQueryDiagnosticsPublicationPool::Acquire(RuntimeSupport::TShared<FSpatialQueryDiagnostics>& Out) noexcept
{
	if (!bPrepared)
	{
		return ESpatialStatus::Unavailable;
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
