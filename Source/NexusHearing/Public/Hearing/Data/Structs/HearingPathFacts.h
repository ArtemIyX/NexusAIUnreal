#pragma once

#include "Hearing/Data/Structs/HearingTerrainSample.h"

namespace Nexus::Hearing
{
struct FHearingPathFacts
{
	FHearingTerrainSample Terrain;
	double GroundLossDb = 0.0;
	double VegetationLossDb = 0.0;
};
}
