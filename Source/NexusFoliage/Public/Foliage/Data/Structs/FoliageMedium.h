#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"
#include "Foliage/FoliageTypes.h"

namespace Nexus::Foliage
{
struct FFoliageMedium
{
	FFoliageKey Key = 0;
	FFoliageVector MinMetres{};
	FFoliageVector MaxMetres{};
	double Sigma = 0.0;
};
}
