#include "VisionMath.h"

#include <limits>

namespace Nexus::Vision
{
std::size_t FVisionMath::SaturatingAdd(const std::size_t Lhs, const std::size_t Rhs) noexcept
{
	constexpr std::size_t Limit = (std::numeric_limits<std::size_t>::max)();
	return Lhs > Limit - Rhs ? Limit : Lhs + Rhs;
}
}
