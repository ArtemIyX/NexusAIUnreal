#pragma once

#include "StimulusBus/Data/Structs/StimulusInput.h"

namespace Nexus::StimulusBus
{
struct FStimulusEvent
{
	FStimulusInput Input;
	FStimulusCount PayloadOffset = 0;
	FStimulusCount PayloadLength = 0;

	[[nodiscard]] bool operator==(const FStimulusEvent&) const = default;
};
}
