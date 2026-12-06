#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationClock
{
	FReservationTick CurrentTick;
	FReservationGeneration MaxGeneration;
};
}
