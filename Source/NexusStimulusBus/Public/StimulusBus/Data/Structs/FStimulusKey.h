#pragma once

#include "StimulusBus/Data/StimulusIds.h"
#include "StimulusBus/Data/Structs/FStimulusSource.h"

namespace Nexus::StimulusBus
{
struct FStimulusKey
{
	FStimulusTime SimTimeUs = 0;
	FStimulusSource Source;
	FStimulusCategoryId Category = 0;
	FStimulusSequence Sequence = 0;
	FStimulusEmitterId Emitter = 0;

	[[nodiscard]] std::strong_ordering operator<=>(const FStimulusKey&) const = default;
};
}
