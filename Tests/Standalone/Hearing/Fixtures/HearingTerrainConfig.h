#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

namespace Nexus::Hearing::Tests
{
struct FHearingTerrainConfig
{
	// Origin.Z is the synthetic flat region's surface height.
	FHearingPosition Origin;
	double CellWidthM = 4.0;
	double CellDepthM = 4.0;
	FHearingCount CountX = 0;
	FHearingCount CountY = 0;
	FHearingGeneration Generation = 0;
	bool bIsAuthoritativelyFlat = false;
};
}
