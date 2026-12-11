#pragma once

#include "Foliage/Bake/FoliageBakeResult.h"
#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "Math/Vector.h"

namespace Nexus::Foliage
{
struct FFoliageEditorBakeOutput
{
	FFoliageBakeResult Fit{};
	FVector LocalCentreCentimetres = FVector::ZeroVector;
	FFoliageCookedBytes CookedProfile{};
};
}
