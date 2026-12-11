#pragma once

#include "Foliage/Bake/FoliageBakeResult.h"
#include "Math/Vector.h"
#include <vector>

namespace Nexus::Foliage
{
struct FFoliageEditorBakeOutput
{
	FFoliageBakeResult Fit{};
	FVector LocalCentreCentimetres = FVector::ZeroVector;
	std::vector<std::byte> CookedProfile{};
};
}
