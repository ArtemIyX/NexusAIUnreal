#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

namespace Nexus::Hearing::Tests
{
struct FHearingListenerBucketMember
{
	FHearingPosition BucketKey;
	FHearingCount Listener = 0;
};
}
