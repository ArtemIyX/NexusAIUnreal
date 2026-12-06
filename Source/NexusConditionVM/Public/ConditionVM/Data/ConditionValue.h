#pragma once

#include <cstdint>
#include <variant>

namespace Nexus::ConditionVM
{
using FConditionValue = std::variant<std::monostate, bool, std::int32_t, float>;
}
