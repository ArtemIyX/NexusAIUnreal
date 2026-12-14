#pragma once

#include "Spatial/SpatialTileKey.h"

namespace Nexus::Spatial
{
// IDs belong to one host-issued tile key. A tile lifetime is never reused while requests can drain.
struct FSpatialRevision
{
	FSpatialTileKey Key;
	std::uint64_t Tile = 0;
	std::uint64_t Navigation = 0;
	std::uint64_t Collision = 0;

	[[nodiscard]] bool IsValid() const noexcept
	{
		return Key.IsValid() && Tile != 0 && Navigation != 0 && Collision != 0;
	}

	[[nodiscard]] bool operator==(const FSpatialRevision&) const noexcept = default;

	[[nodiscard]] bool CanFollow(const FSpatialRevision& Previous) const noexcept
	{
		return (!Previous.IsValid() || Key == Previous.Key) && (Tile > Previous.Tile || (Tile == Previous.Tile
			&& Navigation >= Previous.Navigation && Collision >= Previous.Collision));
	}
};
}
