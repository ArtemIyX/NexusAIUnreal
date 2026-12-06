#pragma once

#include "ReservationChangeKind.h"
#include "Reservations/Data/Structs/ReservationHandle.h"
#include "Reservations/Data/Structs/ReservationOwner.h"

namespace Nexus::Reservations
{
struct FReservationChange
{
	EReservationChangeKind Kind = EReservationChangeKind::Claim;
	FReservationOwner Owner;
	FReservationTick Deadline = 0;
	FReservationPriority Priority = 0;
	FReservationSlotIndex SlotIndex = FReservationLimits::InvalidSlotIndex;
	FReservationGeneration Generation = 0;
};
}
