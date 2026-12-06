#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationSlotState : std::uint8_t
{
	Free,
	Occupied,
	Retired,
};
}
