#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationMode : std::uint8_t
{
	Serial,
	Parallel,
};
}
