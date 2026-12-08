#pragma once

#include "StimulusBus/Data/Structs/FAmbientMessage.h"
#include "StimulusBus/Data/Structs/FStimulusEvent.h"
#include "StimulusBus/Data/Structs/FStimulusFrameInfo.h"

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
