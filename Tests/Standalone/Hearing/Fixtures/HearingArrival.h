#pragma once

#include "HearingWorkKey.h"
#include "Hearing/Data/Structs/HearingPropagationResult.h"

namespace Nexus::Hearing::Tests
{
struct FHearingArrival
{
	FHearingWorkKey Key;
	FHearingPropagationResult Result;
};
}
