#pragma once

#include "Hearing/Data/Enums/HearingBand.h"
#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/Data/Enums/HearingTerrainUse.h"
#include "Hearing/Data/HearingTypes.h"

namespace Nexus::Hearing
{
struct FHearingPropagationResult
{
	EHearingStatus Status = EHearingStatus::Uninitialized;
	EHearingTerrainUse TerrainUse = EHearingTerrainUse::NotEvaluated;
	// Propagation fields have meaning only when Status == Ok.
	FHearingTimeUs ArrivalUs = 0;
	double ReceivedDb = 0.0;
	EHearingBand Band = EHearingBand::Low;

	[[nodiscard]] bool operator==(const FHearingPropagationResult&) const = default;
};
}
