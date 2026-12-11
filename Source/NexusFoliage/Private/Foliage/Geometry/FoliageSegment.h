#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"

namespace Nexus::Foliage
{
struct FFoliageSegment
{
	FFoliageVector From{};
	FFoliageVector Delta{};
	double Length = 0.0;
};
}
