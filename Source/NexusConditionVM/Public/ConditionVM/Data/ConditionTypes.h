#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
using FConditionAbiVersion = std::uint16_t;
using FConditionByteOffset = std::uint16_t;
using FConditionInstructionIndex = std::uint16_t;
using FConditionStackDepth = std::uint8_t;
using FConditionEventMask = std::uint32_t;
}
