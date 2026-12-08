#pragma once

#include "StimulusBus/Data/Structs/FStimulusEvent.h"

namespace Nexus::StimulusBus
{
struct FStimulusLaneRow
{
	FStimulusEvent Event;
	std::int16_t Priority = 0;
};
}
