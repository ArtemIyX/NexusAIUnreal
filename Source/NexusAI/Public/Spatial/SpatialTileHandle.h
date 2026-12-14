#pragma once

#include "Spatial/SpatialTileKey.h"
#include "UObject/ObjectKey.h"
#include <cstdint>

namespace Nexus::Spatial
{
// A handle is local to the world subsystem that issued it.
struct FSpatialTileHandle
{
	std::uint32_t Slot = 0;
	std::uint64_t Generation = 0;
	FSpatialTileKey Key;
	FObjectKey Issuer;

	[[nodiscard]] bool operator==(const FSpatialTileHandle&) const noexcept = default;
};
}
