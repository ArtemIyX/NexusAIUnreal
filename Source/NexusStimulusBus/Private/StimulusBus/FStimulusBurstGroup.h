#pragma once

#include "StimulusBus/Data/Structs/FStimulusInput.h"

namespace Nexus::StimulusBus
{
struct FStimulusBurstGroup
{
	FStimulusInput Aggregate;
	FStimulusTime WindowUs;
};
} // namespace Nexus::StimulusBus
