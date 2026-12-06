#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationOwner
{
	FReservationOwnerId Id = 0;
	FReservationGeneration Generation = 0;

	[[nodiscard]] bool operator==(const FReservationOwner&) const noexcept = default;
};
}
