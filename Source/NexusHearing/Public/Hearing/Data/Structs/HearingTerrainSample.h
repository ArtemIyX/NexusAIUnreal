#pragma once

#include "Hearing/Data/Enums/HearingTerrainQuality.h"

namespace Nexus::Hearing
{
struct FHearingTerrainSample
{
	// The provider owns coverage validation and may certify only a complete,
	// current-generation path for which the normal horizon rule is clear.
	EHearingTerrainQuality Quality = EHearingTerrainQuality::Missing;
	double HorizonElevationDeg = 0.0;
	double HiddenMarginDeg = 0.0;
};
}
