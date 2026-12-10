#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

namespace Nexus::Hearing::Tests
{
struct FHearingListenerBucket
{
	FHearingPosition Min;
	FHearingPosition Max;
	FHearingCount Begin = 0;
	FHearingCount End = 0;
};
}
