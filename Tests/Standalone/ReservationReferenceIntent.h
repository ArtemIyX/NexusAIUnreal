#pragma once

#include "ReservationReferenceAction.h"
#include "Reservations/ReservationTable.h"

namespace Nexus::Reservations::Tests
{
struct FReservationReferenceIntent
{
	EReservationReferenceAction Action;
	std::uint32_t Resource;
	FReservationOwner Owner;
	std::size_t Token;
	std::uint64_t Ticks;
	std::int32_t Priority;
};
}
