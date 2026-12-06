#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationPublicationPauseState : std::uint8_t
{
	Armed,
	Paused,
	Released,
};
}
