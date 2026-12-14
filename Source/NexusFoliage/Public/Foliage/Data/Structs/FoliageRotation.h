#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"

namespace Nexus::Foliage
{
struct FFoliageRotation
{
	// Orthonormal frame. Local Z defines the density split.
	FFoliageVector X{1.0, 0.0, 0.0};
	FFoliageVector Y{0.0, 1.0, 0.0};
	FFoliageVector Z{0.0, 0.0, 1.0};
};
}
