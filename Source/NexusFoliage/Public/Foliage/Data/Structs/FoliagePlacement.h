#pragma once

#include "Foliage/Data/Structs/FoliageRotation.h"
#include "Foliage/FoliageTypes.h"

namespace Nexus::Foliage
{
struct FFoliagePlacement
{
	FFoliageKey Key = 0;
	FFoliageKey ProfileKey = 0;
	FFoliageVector CentreMetres{};
	FFoliageVector Scale{1.0, 1.0, 1.0};
	FFoliageRotation Rotation{};
	double DensityMultiplier = 1.0;
};
}
