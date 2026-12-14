#pragma once

#include "StimulusBus/Data/Structs/AmbientMessage.h"
#include "StimulusBus/Data/Structs/StimulusEvent.h"
#include "StimulusBus/Data/Structs/StimulusFrameInfo.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

#include <cstddef>

namespace Nexus::StimulusBus
{
struct FStimulusBusConfig;

struct FStimulusBatch
{
	[[nodiscard]] bool TryReserve(const FStimulusBusConfig& Config) noexcept;

	FStimulusFrameInfo Frame;
	RuntimeSupport::FBuffer<FStimulusEvent> Events;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	RuntimeSupport::FBuffer<FAmbientMessage> Ambient;
};
}
