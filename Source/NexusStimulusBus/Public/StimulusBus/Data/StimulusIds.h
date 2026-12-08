#pragma once

#include <cstdint>

namespace Nexus::StimulusBus
{
using FStimulusTime = std::uint64_t;
using FStimulusFrameId = std::uint64_t;
using FStimulusCategoryId = std::uint16_t;
using FStimulusEmitterId = std::uint32_t;
using FStimulusSequence = std::uint32_t;
using FStimulusCount = std::uint32_t;
using FStimulusLaneId = std::uint32_t;
using FStimulusFlags = std::uint8_t;
}
