#pragma once

#include <cstdint>

namespace Nexus::Reservations
{
struct FReservationMaintenanceStats
{
	std::uint64_t ExpiredClaims = 0;
	std::uint64_t InvalidatedClaims = 0;
	std::uint64_t RetiredSlots = 0;
};
}
