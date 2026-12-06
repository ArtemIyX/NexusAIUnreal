#pragma once

#include "Reservations/Data/ReservationTypes.h"

namespace Nexus::Reservations
{
struct FReservationWorkerStats
{
	std::uint64_t PublicationRetries = 0;
	std::uint64_t ContentionFailures = 0;
	std::uint64_t ScratchFailures = 0;
	// Includes the peak candidate size even when its publication failed.
	FReservationSlotIndex ScratchHighWaterSlots = 0;
};
}
