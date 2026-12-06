#pragma once

#include "ReservationChangeResult.h"
#include "ReservationClock.h"

namespace Nexus::Reservations
{
struct FReservationChange;
struct FReservationRecord;
struct FReservationRecordEdit;
struct FReservationSlot;

class FReservationStateMachine
{
public:
	[[nodiscard]] static FReservationChangeResult Apply(
		const FReservationRecordEdit& Edit, const FReservationChange& Change, const FReservationClock& Clock) noexcept;

	static void Clear(
		FReservationRecord& Record, FReservationSlot& Slot, FReservationGeneration MaxGeneration) noexcept;

private:
	[[nodiscard]] static FReservationChangeResult Claim(
		const FReservationRecordEdit& Edit, const FReservationChange& Change, const FReservationClock& Clock) noexcept;
	[[nodiscard]] static EReservationStatus ValidateLive(
		const FReservationSlot& Slot, const FReservationChange& Change, FReservationTick CurrentTick) noexcept;
};
}
