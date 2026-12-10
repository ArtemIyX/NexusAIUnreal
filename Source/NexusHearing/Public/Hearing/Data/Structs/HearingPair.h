#pragma once

#include "Hearing/Data/Structs/HearingPathFacts.h"
#include "Hearing/Data/Structs/HearingSound.h"

namespace Nexus::Hearing
{
struct FHearingPair
{
	FHearingSound Sound;
	FHearingPosition Listener;
	FHearingPathFacts Path;
};
}
