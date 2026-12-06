#pragma once

#include "Reservations/Data/Enums/ReservationSlotState.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

namespace Nexus::Reservations
{
struct FReservationSlot
{
	FReservationOwner Owner;
	FReservationTick ExpiryTick = 0;
	FReservationPriority Priority = 0;
	FReservationGeneration Generation = 0;
	EReservationSlotState State = EReservationSlotState::Free;
};
}
