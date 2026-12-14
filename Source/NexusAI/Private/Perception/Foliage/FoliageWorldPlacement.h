#pragma once

#include "Foliage/FoliageTypes.h"
#include "Math/Transform.h"

namespace Nexus::Foliage
{
struct FFoliageWorldPlacement
{
	FFoliageKey Key = 0;
	FFoliageKey ProfileKey = 0;
	// Transform maps the optical centre to world centimetres.
	FTransform Transform = FTransform::Identity;
	double DensityMultiplier = 1.0;
};
}
