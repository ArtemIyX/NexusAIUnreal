#pragma once

#include "Reservations/Data/Structs/ReservationHandle.h"
#include "Reservations/Data/Structs/ReservationOwner.h"
#include "Reservations/Data/Structs/ReservationWorker.h"

namespace Nexus::Reservations
{
struct FReservationReleaseRequest
{
	FReservationHandle Handle;
	FReservationOwner Owner;
	FReservationWorker Worker{};
};
}
