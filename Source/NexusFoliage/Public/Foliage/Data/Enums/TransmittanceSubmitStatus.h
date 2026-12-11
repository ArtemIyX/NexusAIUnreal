#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
enum class ETransmittanceSubmitStatus : std::uint8_t
{
	Accepted,
	Capacity,
	Unavailable,
	InvalidInput
};
}
