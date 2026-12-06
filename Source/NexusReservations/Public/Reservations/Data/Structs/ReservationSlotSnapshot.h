#pragma once

#include "Reservations/ReservationLimits.h"
#include "Reservations/Data/Enums/ReservationSlotState.h"
#include "Reservations/Data/Structs/ReservationKey.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

namespace Nexus::Reservations
{
struct FReservationSlotSnapshot
{
	FReservationKey Key;
	FReservationResourceIndex ResourceIndex = FReservationLimits::InvalidResourceIndex;
	FReservationSlotIndex SlotIndex = FReservationLimits::InvalidSlotIndex;
	FReservationGeneration Generation = 0;
	FReservationOwner Owner;
	FReservationTick ExpiryTick = 0;
	FReservationPriority Priority = 0;
	EReservationSlotState State = EReservationSlotState::Free;
};
}
