#pragma once

#include "ReservationChangeResult.h"

namespace Nexus::Reservations
{
class FReservationStorage;
struct FReservationChange;
struct FReservationRecordRead;
struct FReservationWorkerArena;

class FReservationPublisher
{
public:
	[[nodiscard]] static FReservationChangeResult Apply(FReservationStorage& Storage,
		FReservationResourceIndex Resource, const FReservationChange& Change, FReservationWorkerIndex Worker) noexcept;
	static void Reconcile(FReservationStorage& Storage) noexcept;

private:
	[[nodiscard]] static FReservationResourceIndex Stage(
		FReservationStorage& Storage, const FReservationRecordRead& Input, FReservationWorkerArena& Arena) noexcept;
	static void ReconcileRecord(
		FReservationStorage& Storage, FReservationResourceIndex Resource, FReservationResourceIndex Published) noexcept;
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
	static void PauseAfterRead(const FReservationWorkerArena& Arena) noexcept;
#endif
};
}
