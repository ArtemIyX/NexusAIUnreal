#pragma once

#include <cstdint>
#include <variant>

namespace Nexus::Blackboard
{
using FBlackboardKeyId = std::uint16_t;
using FBlackboardOffset = std::uint16_t;
using FBlackboardSize = std::uint16_t;
using FBlackboardWriterId = std::uint8_t;
using FBlackboardLayoutHash = std::uint32_t;
using FBlackboardDefaultValue = std::variant<bool, std::int32_t, float>;
}
