#pragma once

#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

namespace Nexus::Hearing
{
struct FHearingSound
{
	FHearingTimeUs EmissionUs = 0;
	FHearingCategoryId Category = 0;
	FHearingPosition Source;
	// Nominal source SPL at the configured reference distance (normally 1 m).
	double SourceDbAtReference = 0.0;
};
}
