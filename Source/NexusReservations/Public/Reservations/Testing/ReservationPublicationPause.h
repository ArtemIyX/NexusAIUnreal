#pragma once

#include "Reservations/Testing/ReservationPublicationPauseState.h"

#include <atomic>

namespace Nexus::Reservations
{
struct FReservationPublicationPause
{
	std::atomic<EReservationPublicationPauseState> State{EReservationPublicationPauseState::Armed};
};
}
