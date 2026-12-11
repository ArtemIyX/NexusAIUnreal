#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefNavigationStatus : std::uint8_t
{
	Available,
	Blocked,
	Unknown
};
}
