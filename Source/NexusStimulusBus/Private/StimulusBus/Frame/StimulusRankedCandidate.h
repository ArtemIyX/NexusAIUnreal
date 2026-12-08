#pragma once

#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
struct FStimulusRankedCandidate
{
	FStimulusCount ChronologicalIndex;
	FStimulusCount PayloadLength;
	float Strength;
	std::int16_t Priority;
	FStimulusCategoryId Category;
};
}
