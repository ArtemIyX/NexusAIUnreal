#include "ReservationPublisher.h"

#include "ReservationExpiryWheel.h"
#include "ReservationInsights.h"
#include "ReservationStateMachine.h"
#include "ReservationStorage.h"

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
#include "Reservations/Testing/ReservationPublicationPause.h"
#endif

#include <algorithm>
#include <atomic>
#include "NexusRuntimeSupport/NexusDiagnostics.h"

namespace Nexus::Reservations
{
FReservationChangeResult FReservationPublisher::Apply(FReservationStorage& Storage,
	const FReservationResourceIndex Resource, const FReservationChange& Change,
	const FReservationWorkerIndex Worker) noexcept
{
	NEXUSRESERVATIONS_SCOPE(NexusReservations_Publish);
	FReservationWorkerArena& Arena = Storage.Workers[Worker];
	const FReservationClock Clock = Storage.GetClock();
	for (std::uint32_t Attempt = 0; Attempt < Storage.Config.PublicationAttempts; ++Attempt)
	{
		FReservationResourceIndex Published = Storage.LoadPublished(Resource);
		const FReservationRecordRead Input = Storage.Read(Published);
#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
		PauseAfterRead(Arena);
#endif
		const FReservationChangeResult Result = FReservationStateMachine::Inspect(Input, Change, Clock);
		if (!Result.bDidChange)
		{
			return Result;
		}
		if (Input.Record.Capacity > Storage.Config.ScratchSlotsPerWorker - Arena.UsedSlots)
		{
			++Arena.Stats.ScratchFailures;
			return {EReservationStatus::ScratchExhausted};
		}

		const FReservationResourceIndex Candidate = Stage(Storage, Input, Arena);
		FReservationStateMachine::Commit(Storage.Edit(Candidate), Change, Result, Clock.MaxGeneration);
		if (Storage.Published[Resource].compare_exchange_strong(
				Published, Candidate, std::memory_order_release, std::memory_order_relaxed))
		{
			++Arena.UsedRecords;
			Arena.UsedSlots += Input.Record.Capacity;
			return Result;
		}
		// The candidate was never visible. Reuse its arena range only after inspecting a fresh acquired snapshot.
		++Arena.Stats.PublicationRetries;
	}
	++Arena.Stats.ContentionFailures;
	return {EReservationStatus::Contention};
}

FReservationResourceIndex FReservationPublisher::Stage(
	FReservationStorage& Storage, const FReservationRecordRead& Input, FReservationWorkerArena& Arena) noexcept
{
	NEXUS_CHECKF(Arena.UsedRecords <= Arena.UsedSlots, "Reservation arena holds more records than slots");
	const FReservationResourceIndex Index = Arena.FirstRecord + Arena.UsedRecords;
	FReservationRecord& Candidate = Storage.Records[Index];
	Candidate = Input.Record;
	Candidate.FirstSlot = Arena.FirstSlot + Arena.UsedSlots;
	const FReservationRecordEdit Edit = Storage.Edit(Index);
	std::copy(Input.Slots.begin(), Input.Slots.end(), Edit.Slots.begin());
	const FReservationSlotIndex StagedSlots = Arena.UsedSlots + Candidate.Capacity;
	Arena.Stats.ScratchHighWaterSlots = std::max(Arena.Stats.ScratchHighWaterSlots, StagedSlots);
	return Index;
}

void FReservationPublisher::Reconcile(FReservationStorage& Storage) noexcept
{
	NEXUSRESERVATIONS_SCOPE(NexusReservations_Reconcile);
	for (FReservationResourceIndex Resource = 0; Resource < Storage.Keys.size(); ++Resource)
	{
		const FReservationResourceIndex Published = Storage.LoadPublished(Resource);
		if (Published != Resource)
		{
			ReconcileRecord(Storage, Resource, Published);
			Storage.Published[Resource].store(Resource, std::memory_order_relaxed);
		}
	}
	// The host joined readers as well as writers. No handle to any old record can remain in flight.
	for (FReservationWorkerArena& Arena : Storage.Workers)
	{
		Arena.UsedRecords = 0;
		Arena.UsedSlots = 0;
	}
}

void FReservationPublisher::ReconcileRecord(FReservationStorage& Storage, const FReservationResourceIndex Resource,
	const FReservationResourceIndex Published) noexcept
{
	const FReservationRecordRead Latest = Storage.Read(Published);
	const FReservationRecordEdit Stable = Storage.Edit(Resource);
	NEXUS_CHECKF(
		Latest.Record.Capacity == Stable.Record.Capacity, "Published reservation layouts have different capacities");
	// Only the latest published value matters to the private wheel after the join.
	for (FReservationSlotIndex Local = 0; Local < Stable.Slots.size(); ++Local)
	{
		FReservationSlot& Before = Stable.Slots[Local];
		const FReservationSlot& After = Latest.Slots[Local];
		if (Before.State != After.State || Before.Generation != After.Generation
			|| Before.ExpiryTick != After.ExpiryTick)
		{
			FReservationExpiryWheel::SyncSlot(Storage, Resource, Stable.Record.FirstSlot + Local, After);
		}
		Before = After;
	}
	Stable.Record.Occupied = Latest.Record.Occupied;
	Stable.Record.Retired = Latest.Record.Retired;
}

#if defined(NEXUSRESERVATIONS_TEST_HOOKS) && NEXUSRESERVATIONS_TEST_HOOKS
void FReservationPublisher::PauseAfterRead(const FReservationWorkerArena& Arena) noexcept
{
	if (Arena.Pause == nullptr)
	{
		return;
	}
	EReservationPublicationPauseState State = EReservationPublicationPauseState::Armed;
	if (Arena.Pause->State.compare_exchange_strong(
			State, EReservationPublicationPauseState::Paused, std::memory_order_release, std::memory_order_relaxed))
	{
		Arena.Pause->State.notify_all();
		Arena.Pause->State.wait(EReservationPublicationPauseState::Paused, std::memory_order_acquire);
	}
}
#endif
}
