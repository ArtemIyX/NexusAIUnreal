#pragma once

#include "ReservationSlot.h"

#include <span>

namespace Nexus::Reservations
{
struct FReservationRecord;

struct FReservationRecordRead
{
	const FReservationRecord& Record;
	std::span<const FReservationSlot> Slots;
};
}
