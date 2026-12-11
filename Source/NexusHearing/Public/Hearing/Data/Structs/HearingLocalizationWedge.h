#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

namespace Nexus::Hearing
{
struct FHearingLocalizationWedge
{
	FHearingPosition OriginM{};
	FHearingPosition Direction{};
	double AngularSigmaRad = 0.0;
	double MinRangeM = 0.0;
	double MaxRangeM = 0.0;
	double Confidence = 0.0;
	FHearingTimeUs SampleUs = 0;
	FHearingTimeUs ArrivalUs = 0;
};
}
