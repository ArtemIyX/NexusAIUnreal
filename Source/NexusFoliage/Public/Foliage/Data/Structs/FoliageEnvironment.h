#pragma once

#include "Foliage/Data/Structs/FoliageMedium.h"
#include <span>

namespace Nexus::Foliage
{
struct FFoliageEnvironment
{
	double FogSigma = 0.0;
	double FogBaseHeightMetres = 0.0;
	double FogFalloffPerMetre = 0.0;
	std::span<const FFoliageMedium> SmokeAndGas{};
};
}
