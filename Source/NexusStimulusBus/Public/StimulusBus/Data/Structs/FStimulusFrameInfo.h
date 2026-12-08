#pragma once

#include "StimulusBus/Data/Structs/FStimulusFrameStats.h"

namespace Nexus::StimulusBus
{
struct FStimulusFrameInfo
{
	FStimulusFrameId Id = 0;
	FStimulusTime PublicationTimeUs = 0;
	// Cumulative saturating telemetry since initialization. Discarding a rejected
	// frame advances both counters. Delivery order is frame ID order.
	std::uint64_t DiscardedFrames = 0;
	std::uint64_t RejectedFrames = 0;
	FStimulusFrameStats Stats;
};
}
