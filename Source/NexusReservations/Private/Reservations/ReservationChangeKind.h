#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
enum class EReservationChangeKind : std::uint8_t
{
	Claim,
	Renew,
	Release,
};
}
