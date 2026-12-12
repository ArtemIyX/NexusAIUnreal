#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialTileKey
{
	std::uint64_t World = 0;
	std::uint64_t Tile = 0;

	[[nodiscard]] bool IsValid() const noexcept { return World != 0 && Tile != 0; }
	[[nodiscard]] bool operator==(const FSpatialTileKey&) const noexcept = default;
};
}
