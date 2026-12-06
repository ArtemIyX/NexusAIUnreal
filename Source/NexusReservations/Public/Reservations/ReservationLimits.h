#pragma once

#include "Reservations/Data/ReservationTypes.h"

#include <limits>

namespace Nexus::Reservations
{
class FReservationLimits
{
public:
	static constexpr FReservationResourceIndex InvalidResourceIndex =
		std::numeric_limits<FReservationResourceIndex>::max();
	static constexpr FReservationSlotIndex InvalidSlotIndex = std::numeric_limits<FReservationSlotIndex>::max();
	static constexpr FReservationWorkerIndex InvalidWorkerIndex = std::numeric_limits<FReservationWorkerIndex>::max();
	static constexpr FReservationResourceIndex DefaultMaxResources = 4096;
	static constexpr FReservationSlotIndex DefaultMaxSlotsPerResource = 64;
	static constexpr FReservationSlotIndex DefaultMaxTotalSlots = 65536;
	static constexpr FReservationTick DefaultMaxLeaseTicks = 600;
	static constexpr FReservationGeneration DefaultMaxGeneration = std::numeric_limits<FReservationGeneration>::max();
	static constexpr FReservationWorkerIndex MaxWorkers = 64;
	static constexpr std::uint32_t DefaultPublicationAttempts = 4;
	static constexpr std::uint32_t MaxPublicationAttempts = 16;
	static constexpr FReservationSlotIndex DefaultScratchSlotsPerWorker = 1024;
	static constexpr std::uint32_t DefaultExpiryWheelSize = 256;
	static constexpr std::uint32_t MaxExpiryWheelSize = 65536;
};
}
