#pragma once

#include "Reservations/Data/Structs/ReservationHandle.h"
#include "Reservations/Data/Structs/ReservationOwner.h"
#include "Reservations/Data/Structs/ReservationWorker.h"

namespace Nexus::Reservations
{
struct FReservationRenewRequest
{
	FReservationHandle Handle;
	FReservationOwner Owner;
	FReservationTick LeaseTicks = 0;
	FReservationWorker Worker{};
};
}
