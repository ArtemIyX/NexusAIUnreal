#pragma once

#include <cstdint>

namespace Nexus::ConditionVM
{
class FConditionNumeric
{
public:
	[[nodiscard]] static bool IsFiniteBits(std::uint32_t Bits) noexcept;
};
}
