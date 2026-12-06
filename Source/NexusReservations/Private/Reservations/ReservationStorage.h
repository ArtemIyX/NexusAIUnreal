#pragma once

#include "ReservationClock.h"
#include "ReservationRecord.h"
#include "ReservationRecordEdit.h"
#include "ReservationSlot.h"
#include "Reservations/Data/Structs/ReservationConfig.h"
#include "Reservations/Data/Structs/ReservationKey.h"

#include <span>
#include <vector>

namespace Nexus::Reservations
{
class FReservationStorage
{
public:
	[[nodiscard]] FReservationRecordEdit Edit(FReservationResourceIndex Index) noexcept;
	[[nodiscard]] std::span<const FReservationSlot> ReadSlots(FReservationResourceIndex Index) const noexcept;
	[[nodiscard]] FReservationClock GetClock() const noexcept { return {CurrentTick, Config.MaxGeneration}; }

	FReservationConfig Config;
	std::vector<FReservationKey> Keys;
	std::vector<FReservationRecord> Records;
	std::vector<FReservationSlot> Slots;
	FReservationTick CurrentTick = 0;
	FReservationPhase Phase = 0;
	bool bIsWorkerPhase = false;
};
}
