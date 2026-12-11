#pragma once

#include <cstddef>
#include <cstdint>

namespace Nexus::Vision
{
struct FVisionTransmittanceStats
{
	std::uint64_t Fallback = 0;
	std::uint64_t MediaBudgetExhausted = 0;
	std::uint64_t MediaFailed = 0;
	std::uint64_t SolidFailed = 0;
	std::size_t Outstanding = 0;
	std::size_t ReservedBytes = 0;
};
}
