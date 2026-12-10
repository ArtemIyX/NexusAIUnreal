#pragma once

#include "Hearing/Data/Enums/HearingTerrainPolicy.h"
#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing
{
struct FHearingConfig
{
	FHearingCount MaxCategories = 256;
	FHearingCount MaxPairs = 65'536;
	double MaxAbsCoordinateM = 1.0e7;
	double MaxAbsSourceDb = 1'000.0;
	double MaxPathLossDb = 1.0e6;
	double ReferenceDistanceM = 1.0;
	EHearingTerrainPolicy TerrainPolicy = EHearingTerrainPolicy::Flat;
};
}
