#include "ConditionNumeric.h"

#include <limits>

namespace Nexus::ConditionVM
{
static_assert(sizeof(float) == sizeof(std::uint32_t) && std::numeric_limits<float>::is_iec559);

bool FConditionNumeric::IsFiniteBits(const std::uint32_t Bits) noexcept
{
	constexpr std::uint32_t ExponentMask = 0x7F800000;
	return (Bits & ExponentMask) != ExponentMask;
}
}
