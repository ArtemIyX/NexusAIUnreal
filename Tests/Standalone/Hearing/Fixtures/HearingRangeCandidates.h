#pragma once

#include "Hearing/Data/Enums/HearingStatus.h"
#include "Hearing/Data/HearingTypes.h"
#include "Hearing/Data/Structs/HearingPosition.h"

#include <array>
#include <cstddef>

namespace Nexus::Hearing::Tests
{
struct FHearingRangeCandidates
{
	static constexpr std::size_t Chunk = 64;
	std::array<FHearingPosition, Chunk> Positions;
	std::array<FHearingCount, Chunk> Listeners;
	std::array<EHearingStatus, Chunk> Results;
	std::size_t Count = 0;
};
}
