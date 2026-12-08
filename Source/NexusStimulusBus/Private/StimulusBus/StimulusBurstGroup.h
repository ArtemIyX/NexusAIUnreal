#pragma once

#include "StimulusBus/Data/Structs/StimulusInput.h"

namespace Nexus::StimulusBus
{
struct FStimulusBurstGroup
{
	FStimulusInput Aggregate;
	FStimulusTime WindowUs;
};
} // namespace Nexus::StimulusBus
