#pragma once

#include "Reservations/Data/Structs/ReservationKey.h"
#include "Reservations/Data/Structs/ReservationOwner.h"
#include "Reservations/Data/Structs/ReservationWorker.h"

namespace Nexus::Reservations
{
struct FReservationClaimRequest
{
	FReservationKey Key;
	FReservationOwner Owner;
	FReservationTick LeaseTicks = 0;
	FReservationPriority Priority = 0;
	FReservationWorker Worker{};
};
}
