#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationRecord
{
	FReservationSlotIndex FirstSlot = 0;
	FReservationSlotIndex Capacity = 0;
	FReservationSlotIndex Occupied = 0;
	FReservationSlotIndex Retired = 0;
};
}
