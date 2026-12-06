#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationKey
{
	FReservationKind Kind = 0;
	FReservationId Id = 0;

	[[nodiscard]] bool operator==(const FReservationKey&) const noexcept = default;
};
}
