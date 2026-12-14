#pragma once

#include "Reservations/ReservationLimits.h"
#include "Reservations/Data/Enums/ReservationMode.h"
#include "Reservations/Data/Enums/ReservationOwnerLookup.h"
#include <cstddef>

namespace Nexus::Reservations
{
struct FReservationConfig
{
	FReservationIncarnation Incarnation = 0;
	EReservationMode Mode = EReservationMode::Serial;
	FReservationResourceIndex MaxResources = FReservationLimits::DefaultMaxResources;
	FReservationSlotIndex MaxSlotsPerResource = FReservationLimits::DefaultMaxSlotsPerResource;
	FReservationSlotIndex MaxTotalSlots = FReservationLimits::DefaultMaxTotalSlots;
	FReservationTick MaxLeaseTicks = FReservationLimits::DefaultMaxLeaseTicks;
	FReservationGeneration MaxGeneration = FReservationLimits::DefaultMaxGeneration;
	FReservationWorkerIndex WorkerCount = 1;
	std::uint32_t PublicationAttempts = FReservationLimits::DefaultPublicationAttempts;
	FReservationSlotIndex ScratchSlotsPerWorker = FReservationLimits::DefaultScratchSlotsPerWorker;
	// Buckets per wheel rotation. Absolute deadlines are retained across rotations.
	std::uint32_t ExpiryWheelSize = FReservationLimits::DefaultExpiryWheelSize;
	// Explicit SIMD modes require CPU and OS support. Oversized owner lists still use the scan.
	EReservationOwnerLookup OwnerLookup = EReservationOwnerLookup::Auto;
	// Bounds retained payload; transient preparation scratch is separately reported by MeasurePreparation.
	std::size_t MaxReservedBytes = 64 * 1024 * 1024;
};
} // namespace Nexus::Reservations
