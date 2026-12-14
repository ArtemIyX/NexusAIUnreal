#pragma once

#include "ReservationHistoryAction.h"
#include "Reservations/ReservationTable.h"

namespace Nexus::Reservations::Tests
{
struct FReservationHistoryEntry
{
	EReservationHistoryAction Action = EReservationHistoryAction::Query;
	FReservationOwner Owner{};
	FReservationHandle Handle{};
	FReservationResourceState State{};
	EReservationStatus Status = EReservationStatus::NotInitialized;
	std::uint32_t Started = 0;
	std::uint32_t Finished = 0;
};
}
