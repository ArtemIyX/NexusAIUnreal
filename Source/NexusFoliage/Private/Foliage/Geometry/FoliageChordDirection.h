#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"

namespace Nexus::Foliage
{
struct FFoliageChordDirection
{
	FFoliageVector Unit;
	double Length = 0.0;
	double LocalZ = 0.0;
	bool bIsIdentity = false;
	bool bHasNativeFma = false;
};
}
