#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Vision
{
using FVisionTimeUs = std::uint64_t;
using FVisionFrameId = std::uint64_t;
using FVisionObservationId = std::uint64_t;
using FVisionAudienceId = std::uint64_t;
using FVisionSequence = std::uint64_t;
using FVisionPointMask = std::uint8_t;
using FVisionCollisionMask = std::uint32_t;
}
