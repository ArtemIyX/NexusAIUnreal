#pragma once

#include "Foliage/Data/Structs/FoliageWork.h"

namespace Nexus::Foliage
{
struct FFoliageMarchConfig
{
	FFoliageWork Budget{2048, 4096, 256};
	double FogStepMetres = 8.0;
};
}
