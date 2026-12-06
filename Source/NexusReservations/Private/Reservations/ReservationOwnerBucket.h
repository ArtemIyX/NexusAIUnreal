#pragma once

#include "Reservations/Data/ReservationTypes.h"

#include <array>
#include <cstddef>

namespace Nexus::Reservations
{
struct FReservationOwnerBucket
{
	static constexpr std::size_t Width = 8;

	std::array<FReservationOwnerId, Width> Ids{};
	std::array<FReservationGeneration, Width> Generations{};
	std::size_t Count = 0;
};
}
