#pragma once

#include "Reservations/Data/Structs/ReservationWorkerStats.h"

namespace Nexus::Reservations
{
struct FReservationPublicationPause;

struct alignas(64) FReservationWorkerArena
{
	FReservationResourceIndex FirstRecord = 0;
	FReservationSlotIndex FirstSlot = 0;
	FReservationResourceIndex UsedRecords = 0;
	FReservationSlotIndex UsedSlots = 0;
	FReservationWorkerStats Stats;
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	FReservationPublicationPause* Pause = nullptr;
#endif
};
}
