#pragma once

#include "Reservations/ReservationLimits.h"

namespace Nexus::Reservations
{
struct FReservationWorker
{
	FReservationIncarnation Incarnation = 0;
	FReservationPhase Phase = 0;
	FReservationWorkerIndex Index = FReservationLimits::InvalidWorkerIndex;

	[[nodiscard]] bool operator==(const FReservationWorker&) const noexcept = default;
};
}
