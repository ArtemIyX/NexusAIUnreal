#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
enum class ETransmittanceStatus : std::uint8_t
{
	Exact,
	RegionalFallback,
	InvalidInput,
	Unavailable,
	Capacity,
	Cancelled
};
}
