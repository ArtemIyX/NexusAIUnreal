#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityFactUnit : std::uint8_t
{
	Unitless,
	Fraction,
	Count,
	Seconds,
	Metres,
};
}
