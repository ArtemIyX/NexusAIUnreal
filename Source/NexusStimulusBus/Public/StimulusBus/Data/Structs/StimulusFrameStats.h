#pragma once

#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
struct FStimulusFrameStats
{
	// Unknown-category drops and represented input counts saturate at uint64 max.
	std::uint64_t UnknownCategories = 0;
	std::uint64_t RepresentedInputs = 0;
	FStimulusCount Candidates = 0;
	FStimulusCount DroppedForEventCap = 0;
	FStimulusCount DroppedForByteCap = 0;

	[[nodiscard]] bool operator==(const FStimulusFrameStats&) const = default;
};
}
