#pragma once

#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "FoliageWorldMedium.h"
#include "FoliageWorldPlacement.h"
#include "Containers/ArrayView.h"

namespace Nexus::Foliage
{
struct FFoliageWorldPublication
{
	const FFoliageCookedData* Cooked = nullptr;
	FFoliageRevision Revision = 0;
	TConstArrayView<FFoliageWorldPlacement> WorldPlacements{};
	TConstArrayView<FFoliageWorldMedium> SmokeAndGas{};
	std::optional<double> DefaultRegionalSigma{};
	double FogSigma = 0.0;
	double FogBaseHeightCentimetres = 0.0;
	double FogFalloffPerMetre = 0.0;
};
}
