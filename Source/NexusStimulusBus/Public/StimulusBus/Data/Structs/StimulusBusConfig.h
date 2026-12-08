#pragma once

#include "StimulusBus/Data/StimulusIds.h"

namespace Nexus::StimulusBus
{
struct FStimulusBusConfig
{
	FStimulusLaneId WriterLanes = 4;
	FStimulusCount EventsPerLane = 512;
	FStimulusCount BytesPerLane = 64 * 1024;
	FStimulusCount CandidateEvents = 2048;
	FStimulusCount OutputEvents = 256;
	FStimulusCount OutputBytes = 32 * 1024;
	FStimulusCount RingSlots = 4;
	FStimulusCount AmbientOperations = 64;
};
}
