#pragma once

#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"

#include <cstddef>
#include <vector>

namespace Nexus::StimulusBus
{
struct FStimulusBatch
{
	FStimulusFrameInfo Frame;
	std::vector<FStimulusEvent> Events;
	std::vector<std::byte> Bytes;
	std::vector<FAmbientMessage> Ambient;
};
}
