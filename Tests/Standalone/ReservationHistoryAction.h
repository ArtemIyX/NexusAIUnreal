#pragma once

#include <cstdint>

namespace Nexus::Reservations::Tests
{
enum class EReservationHistoryAction : std::uint8_t
{
	Claim,
	Renew,
	Release,
	Query,
};
}
