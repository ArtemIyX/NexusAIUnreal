#pragma once

#include "Spatial/SpatialTileHandle.h"

namespace Nexus::Spatial
{
struct FSpatialEditorPreviewTileLease
{
	FSpatialTileHandle Tile;
	std::uint32_t Holder = 0;
	std::uint64_t Generation = 0;
};
}
