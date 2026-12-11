#pragma once

#include "Foliage/FoliageTypes.h"
#include "Math/Box.h"

namespace Nexus::Foliage
{
struct FFoliageWorldMedium
{
	FFoliageKey Key = 0;
	FBox BoundsCentimetres{ForceInit};
	double Sigma = 0.0;
};
}
