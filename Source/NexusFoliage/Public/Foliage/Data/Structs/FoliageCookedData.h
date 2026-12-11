#pragma once

#include "Foliage/Data/Structs/FoliageProfile.h"
#include "Foliage/Data/Structs/FoliageGridLayout.h"
#include "Foliage/Data/Structs/FoliagePlacement.h"
#include "Foliage/Data/Structs/FoliageTile.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <cstddef>

namespace Nexus::Foliage
{
using FFoliageCookedBytes = RuntimeSupport::FBuffer<std::byte>;

struct FFoliageCookedData
{
	RuntimeSupport::FBuffer<FFoliageProfile> Profiles{};
	RuntimeSupport::FBuffer<FFoliagePlacement> Placements{};
	RuntimeSupport::FBuffer<FFoliageTile> Tiles{};
	FFoliageGridLayout Layout{};
};
}
