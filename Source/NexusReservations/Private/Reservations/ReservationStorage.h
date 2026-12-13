#pragma once

#include "ReservationClock.h"
#include "ReservationExpiryEntry.h"
#include "ReservationOwnerBucket.h"
#include "ReservationRecord.h"
#include "ReservationRecordEdit.h"
#include "ReservationRecordRead.h"
#include "ReservationWorkerArena.h"
#include "ReservationSlot.h"
#include "Reservations/Data/Structs/ReservationConfig.h"
#include "Reservations/Data/Structs/ReservationKey.h"
#include "Reservations/Data/Structs/ReservationMaintenanceStats.h"

#include <atomic>

#include <span>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::Reservations
{
class FReservationStorage
{
public:
	using FPublishedIndex = std::atomic<FReservationResourceIndex>;

	[[nodiscard]] FReservationRecordEdit Edit(FReservationResourceIndex Index) noexcept;
	[[nodiscard]] FReservationRecordRead Read(FReservationResourceIndex Index) const noexcept;
	[[nodiscard]] FReservationResourceIndex LoadPublished(FReservationResourceIndex Resource) const noexcept;
	[[nodiscard]] std::span<const FReservationSlot> ReadSlots(FReservationResourceIndex Index) const noexcept;
	[[nodiscard]] FReservationClock GetClock() const noexcept
	{
		return {CurrentTick, Config.MaxGeneration};
	}

	FReservationConfig Config;
	RuntimeSupport::FBuffer<FReservationKey> Keys;
	RuntimeSupport::FBuffer<FReservationRecord> Records;
	RuntimeSupport::FBuffer<FReservationSlot> Slots;
	RuntimeSupport::FBuffer<FPublishedIndex> Published;
	RuntimeSupport::FBuffer<FReservationWorkerArena> Workers;
	RuntimeSupport::FBuffer<FReservationSlotIndex> ExpiryHeads;
	RuntimeSupport::FBuffer<FReservationExpiryEntry> ExpiryEntries;
	RuntimeSupport::FBuffer<FReservationOwnerBucket> OwnerBuckets;
	FReservationMaintenanceStats MaintenanceStats;
	FReservationSlotIndex StableSlotCount = 0;
	FReservationTick CurrentTick = 0;
	FReservationPhase Phase = 0;
	bool bIsWorkerPhase = false;
};
} // namespace Nexus::Reservations
