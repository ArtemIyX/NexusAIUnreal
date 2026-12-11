#pragma once

#include <cstdint>

namespace Nexus::Foliage
{
enum class ETransmittancePollStatus : std::uint8_t
{
	Pending,
	Complete,
	Cancelled
};
}
