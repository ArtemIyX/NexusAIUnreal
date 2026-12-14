#pragma once

#include <cstdint>

namespace Nexus::Reservations::Tests
{
enum class EReservationReferenceAction : std::uint8_t
{
	Claim,
	Renew,
	Release,
	Advance,
	Invalidate,
};
}
