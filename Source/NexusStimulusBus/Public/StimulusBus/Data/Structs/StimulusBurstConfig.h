#pragma once

#include "StimulusBus/Data/StimulusIds.h"

#include <limits>

namespace Nexus::StimulusBus
{
struct FStimulusBurstConfig
{
	FStimulusCount ActiveGroups = 64;
	FStimulusCount PendingOutputs = 256; // Must cover all ActiveGroups.
	FStimulusCount MaxCount = (std::numeric_limits<FStimulusCount>::max)();
};
} // namespace Nexus::StimulusBus
