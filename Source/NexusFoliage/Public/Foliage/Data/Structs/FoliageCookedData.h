#pragma once

#include "Foliage/Data/Structs/FoliageProfile.h"
#include "Foliage/Data/Structs/FoliageGridLayout.h"
#include "Foliage/Data/Structs/FoliagePlacement.h"
#include "Foliage/Data/Structs/FoliageTile.h"
#include <vector>

namespace Nexus::Foliage
{
struct FFoliageCookedData
{
	std::vector<FFoliageProfile> Profiles{};
	std::vector<FFoliagePlacement> Placements{};
	std::vector<FFoliageTile> Tiles{};
	FFoliageGridLayout Layout{};
};
}
