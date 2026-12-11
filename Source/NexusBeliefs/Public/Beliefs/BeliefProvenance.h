#pragma once

#include <cstdint>

namespace Nexus::Beliefs
{
enum class EBeliefProvenance : std::uint8_t
{
	None = 0,
	Vision = 1 << 0,
	Hearing = 1 << 1,
	Report = 1 << 2
};
}
