#pragma once

#include "Reservations/ReservationLimits.h"

namespace Nexus::Reservations
{
struct FReservationExpiryEntry
{
	FReservationSlotIndex Previous = FReservationLimits::InvalidSlotIndex;
	FReservationSlotIndex Next = FReservationLimits::InvalidSlotIndex;
	FReservationResourceIndex Resource = FReservationLimits::InvalidResourceIndex;
	FReservationGeneration Generation = 0;
	FReservationTick Deadline = 0;
};
}
