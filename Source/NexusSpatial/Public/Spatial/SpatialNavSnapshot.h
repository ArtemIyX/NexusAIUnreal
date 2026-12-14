#pragma once

#include "Spatial/SpatialBoundary.h"
#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include <span>

namespace Nexus::Spatial
{
class FSpatialNavSnapshot;
using FSpatialNavLease = RuntimeSupport::TShared<const FSpatialNavSnapshot>;

class NEXUSSPATIAL_API FSpatialNavSnapshot
{
	class FConstructionToken
	{
		friend class FSpatialNavSnapshot;
		FConstructionToken() noexcept = default;
	};

public:
	explicit FSpatialNavSnapshot(FConstructionToken) noexcept;
	[[nodiscard]] const FSpatialRevision& GetRevision() const noexcept { return Revision; }
	[[nodiscard]] std::uint64_t GetRetainedStorageBytes() const noexcept;
	[[nodiscard]] std::span<const FSpatialBoundary> GetBoundaries() const noexcept { return {Boundaries.data(), Boundaries.size()}; }

	// Publish only an owned, validated snapshot. Boundaries are returned in ascending stable ID order.
	[[nodiscard]] static ESpatialStatus Create(const FSpatialRevision& Revision,
		std::span<const FSpatialBoundary> Input, FSpatialNavLease& Out) noexcept;

private:
	FSpatialRevision Revision;
	RuntimeSupport::FBuffer<FSpatialBoundary> Boundaries;
};
}
