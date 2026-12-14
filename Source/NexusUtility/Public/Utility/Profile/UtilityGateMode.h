#pragma once

#include <cstdint>

namespace Nexus::Utility
{
enum class EUtilityGateMode : std::uint8_t
{
	Always,
	All,
	Any,
};
}
