#pragma once

#include "Foliage/Data/Structs/FoliageVector.h"
#include "Foliage/FoliageTypes.h"

namespace Nexus::Foliage
{
struct FFoliageProfile
{
	FFoliageKey Key = 0;
	std::uint64_t SourceHash = 0;
	std::uint32_t SamplingVersion = 0;
	FFoliageVector RadiiMetres{};
	double SigmaLow = 0.0;
	double SigmaHigh = 0.0;
	// Height relative to the ellipsoid centre and before placement scaling.
	double SplitHeightMetres = 0.0;
};
}
