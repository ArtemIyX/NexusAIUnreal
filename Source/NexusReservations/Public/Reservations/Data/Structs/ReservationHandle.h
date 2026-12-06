#pragma once

#include "Reservations/ReservationLimits.h"

namespace Nexus::Reservations
{
struct FReservationHandle
{
	FReservationIncarnation Incarnation = 0;
	FReservationResourceIndex ResourceIndex = FReservationLimits::InvalidResourceIndex;
	FReservationSlotIndex SlotIndex = FReservationLimits::InvalidSlotIndex;
	FReservationGeneration Generation = 0;

	[[nodiscard]] bool operator==(const FReservationHandle&) const noexcept = default;
};
}
