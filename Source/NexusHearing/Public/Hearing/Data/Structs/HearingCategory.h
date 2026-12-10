#pragma once

#include "Hearing/Data/Enums/HearingBand.h"
#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing
{
struct FHearingCategory
{
	FHearingCategoryId Id = 0;
	EHearingBand Band = EHearingBand::Low;
	double MaxRangeM = 0.0;
	double AbsorptionDbPerM = 0.0;
	double DiffractionLossDb = 0.0;
};
}
