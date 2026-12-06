#pragma once

#include "Reservations/Data/Structs/ReservationKey.h"

namespace Nexus::Reservations
{
struct FReservationResourceDefinition
{
	FReservationKey Key;
	FReservationSlotIndex Capacity = 0;
};
}
