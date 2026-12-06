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
#include <memory>
#include <span>
#include <vector>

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
	[[nodiscard]] FReservationClock GetClock() const noexcept { return {CurrentTick, Config.MaxGeneration}; }

	FReservationConfig Config;
	std::vector<FReservationKey> Keys;
	std::vector<FReservationRecord> Records;
	std::vector<FReservationSlot> Slots;
	std::unique_ptr<FPublishedIndex[]> Published;
	std::vector<FReservationWorkerArena> Workers;
	std::vector<FReservationSlotIndex> ExpiryHeads;
	std::vector<FReservationExpiryEntry> ExpiryEntries;
	std::vector<FReservationOwnerBucket> OwnerBuckets;
	FReservationMaintenanceStats MaintenanceStats;
	FReservationSlotIndex StableSlotCount = 0;
	FReservationTick CurrentTick = 0;
	FReservationPhase Phase = 0;
	bool bIsWorkerPhase = false;
};
}
