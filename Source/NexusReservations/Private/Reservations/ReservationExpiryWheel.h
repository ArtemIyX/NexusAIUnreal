#pragma once

#include "Reservations/Data/ReservationTypes.h"

#include <cstddef>

namespace Nexus::Reservations
{
class FReservationStorage;
struct FReservationSlot;

class FReservationExpiryWheel
{
public:
	static void Advance(FReservationStorage& Storage, FReservationTick Tick) noexcept;
	static void SyncSlot(FReservationStorage& Storage, FReservationResourceIndex Resource,
		FReservationSlotIndex StableSlot, const FReservationSlot& State) noexcept;
	static void Unlink(FReservationStorage& Storage, FReservationSlotIndex StableSlot) noexcept;

private:
	[[nodiscard]] static std::size_t GetBucket(const FReservationStorage& Storage, FReservationTick Deadline) noexcept;
	static void Link(FReservationStorage& Storage, FReservationResourceIndex Resource, FReservationSlotIndex StableSlot,
		const FReservationSlot& State) noexcept;
	static void ExpireBucket(FReservationStorage& Storage, FReservationTick Tick) noexcept;
	static void Rebuild(FReservationStorage& Storage, FReservationTick Tick) noexcept;
};
}
