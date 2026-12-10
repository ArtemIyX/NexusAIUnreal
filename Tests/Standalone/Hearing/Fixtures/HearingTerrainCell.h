#pragma once

#include "Hearing/Data/HearingTypes.h"

#include <limits>

namespace Nexus::Hearing::Tests
{
class FHearingTerrainGrid;

struct FHearingTerrainCell
{
	static constexpr FHearingCount None = (std::numeric_limits<FHearingCount>::max)();

	FHearingGeneration Generation = 0;
	FHearingCount Index = None;
	const FHearingTerrainGrid* Owner = nullptr;
	FHearingGeneration Revision = 0;
};
}
