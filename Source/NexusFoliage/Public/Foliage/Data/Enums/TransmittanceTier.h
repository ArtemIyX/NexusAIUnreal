#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
enum class ETransmittanceTier : std::uint8_t
{
	Near,
	Far,
	Regional
};
}
