#pragma once

#include "Reservations/ReservationLimits.h"
#include "Reservations/Data/Enums/ReservationStatus.h"

namespace Nexus::Reservations
{
struct FReservationChangeResult
{
	EReservationStatus Status = EReservationStatus::Success;
	FReservationSlotIndex SlotIndex = FReservationLimits::InvalidSlotIndex;
	FReservationGeneration Generation = 0;
	bool bDidChange = false;
};
}
