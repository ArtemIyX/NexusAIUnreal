#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationResourceState
{
	FReservationSlotIndex Capacity = 0;
	FReservationSlotIndex Occupied = 0;
	FReservationSlotIndex Free = 0;
	FReservationSlotIndex Retired = 0;
};
}
