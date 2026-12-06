#pragma once

#include "ReservationSlot.h"

#include <span>

namespace Nexus::Reservations
{
struct FReservationRecord;

struct FReservationRecordEdit
{
	FReservationRecord& Record;
	std::span<FReservationSlot> Slots;
};
}
