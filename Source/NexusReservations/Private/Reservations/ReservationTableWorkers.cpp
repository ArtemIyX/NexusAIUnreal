#include "Reservations/ReservationTable.h"

#include "ReservationStorage.h"

namespace Nexus::Reservations
{
EReservationStatus FReservationTable::GetWorkerStats(
	const FReservationWorkerIndex WorkerIndex, FReservationWorkerStats& OutStats) const noexcept
{
	const EReservationStatus Phase = CheckQuiescence();
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	if (WorkerIndex >= Storage->Workers.size())
	{
		return EReservationStatus::InvalidInput;
	}
	OutStats = Storage->Workers[WorkerIndex].Stats;
	return EReservationStatus::Success;
}

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
EReservationStatus FReservationTable::SetPublicationPauseForTest(
	const FReservationWorkerIndex WorkerIndex, FReservationPublicationPause* const Pause) noexcept
{
	const EReservationStatus Phase = CheckQuiescence();
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	if (WorkerIndex >= Storage->Workers.size())
	{
		return EReservationStatus::InvalidInput;
	}
	Storage->Workers[WorkerIndex].Pause = Pause;
	return EReservationStatus::Success;
}
#endif
}
