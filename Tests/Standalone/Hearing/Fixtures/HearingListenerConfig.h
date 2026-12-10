#pragma once

#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing::Tests
{
struct FHearingListenerConfig
{
	FHearingCount MaxListeners = 0;
	double BucketSizeM = 25.0;
	double MaxAbsCoordinateM = 1.0e7;
};
}
