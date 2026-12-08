#pragma once

#include "StimulusBus/Data/Structs/StimulusEvent.h"

namespace Nexus::StimulusBus
{
struct FStimulusLaneRow
{
	FStimulusEvent Event;
	std::int16_t Priority = 0;
};
}
