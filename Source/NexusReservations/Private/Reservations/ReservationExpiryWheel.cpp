#include "ReservationExpiryWheel.h"

#include "ReservationInsights.h"
#include "ReservationStateMachine.h"
#include "ReservationStorage.h"

#include <algorithm>
#include "NexusRuntimeSupport/NexusDiagnostics.h"

namespace Nexus::Reservations
{
void FReservationExpiryWheel::Advance(FReservationStorage& Storage, const FReservationTick Tick) noexcept
{
	NEXUSRESERVATIONS_SCOPE(NexusReservations_Expire);
	NEXUS_CHECKF(Tick >= Storage.CurrentTick, "Reservation expiry tick moved backwards");
	if (Storage.StableSlotCount == 0)
	{
		return;
	}
	if (Tick - Storage.CurrentTick > Storage.ExpiryHeads.size())
	{
		Rebuild(Storage, Tick);
		return;
	}
	for (FReservationTick Cursor = Storage.CurrentTick; Cursor < Tick;)
	{
		++Cursor;
		ExpireBucket(Storage, Cursor);
	}
}

void FReservationExpiryWheel::SyncSlot(FReservationStorage& Storage, const FReservationResourceIndex Resource,
	const FReservationSlotIndex StableSlot, const FReservationSlot& State) noexcept
{
	const FReservationExpiryEntry& Entry = Storage.ExpiryEntries[StableSlot];
	const bool bIsOccupied = State.State == EReservationSlotState::Occupied;
	if (bIsOccupied && State.ExpiryTick == Entry.Deadline && State.Generation == Entry.Generation)
	{
		return;
	}
	Unlink(Storage, StableSlot);
	if (bIsOccupied)
	{
		Link(Storage, Resource, StableSlot, State);
	}
}

void FReservationExpiryWheel::Unlink(FReservationStorage& Storage, const FReservationSlotIndex StableSlot) noexcept
{
	FReservationExpiryEntry& Entry = Storage.ExpiryEntries[StableSlot];
	if (Entry.Deadline == 0)
	{
		return;
	}
	if (Entry.Previous != FReservationLimits::InvalidSlotIndex)
	{
		Storage.ExpiryEntries[Entry.Previous].Next = Entry.Next;
	}
	else
	{
		Storage.ExpiryHeads[GetBucket(Storage, Entry.Deadline)] = Entry.Next;
	}
	if (Entry.Next != FReservationLimits::InvalidSlotIndex)
	{
		Storage.ExpiryEntries[Entry.Next].Previous = Entry.Previous;
	}
	Entry = {};
}

void FReservationExpiryWheel::Link(FReservationStorage& Storage, const FReservationResourceIndex Resource,
	const FReservationSlotIndex StableSlot, const FReservationSlot& State) noexcept
{
	NEXUS_CHECKF(State.State == EReservationSlotState::Occupied && State.ExpiryTick != 0,
		"Expiry scheduling requires an occupied timed slot");
	NEXUS_CHECKF(Storage.ExpiryEntries[StableSlot].Deadline == 0, "Reservation slot already has a scheduled deadline");
	FReservationSlotIndex& Head = Storage.ExpiryHeads[GetBucket(Storage, State.ExpiryTick)];
	Storage.ExpiryEntries[StableSlot] = {
		FReservationLimits::InvalidSlotIndex, Head, Resource, State.Generation, State.ExpiryTick};
	if (Head != FReservationLimits::InvalidSlotIndex)
	{
		Storage.ExpiryEntries[Head].Previous = StableSlot;
	}
	Head = StableSlot;
}

std::size_t FReservationExpiryWheel::GetBucket(
	const FReservationStorage& Storage, const FReservationTick Deadline) noexcept
{
	return static_cast<std::size_t>(Deadline % Storage.ExpiryHeads.size());
}

void FReservationExpiryWheel::ExpireBucket(FReservationStorage& Storage, const FReservationTick Tick) noexcept
{
	FReservationSlotIndex Index = Storage.ExpiryHeads[GetBucket(Storage, Tick)];
	while (Index != FReservationLimits::InvalidSlotIndex)
	{
		const FReservationExpiryEntry Entry = Storage.ExpiryEntries[Index];
		if (Entry.Deadline <= Tick)
		{
			Unlink(Storage, Index);
			FReservationSlot& Slot = Storage.Slots[Index];
			if (Slot.State == EReservationSlotState::Occupied && Slot.Generation == Entry.Generation
				&& Slot.ExpiryTick == Entry.Deadline)
			{
				FReservationStateMachine::Clear(Storage.Records[Entry.Resource], Slot, Storage.Config.MaxGeneration);
				++Storage.MaintenanceStats.ExpiredClaims;
			}
		}
		Index = Entry.Next;
	}
}

void FReservationExpiryWheel::Rebuild(FReservationStorage& Storage, const FReservationTick Tick) noexcept
{
	std::fill(Storage.ExpiryHeads.begin(), Storage.ExpiryHeads.end(), FReservationLimits::InvalidSlotIndex);
	for (FReservationResourceIndex Resource = 0; Resource < Storage.Keys.size(); ++Resource)
	{
		const FReservationRecordEdit Edit = Storage.Edit(Resource);
		for (FReservationSlotIndex Local = 0; Local < Edit.Slots.size(); ++Local)
		{
			const FReservationSlotIndex StableSlot = Edit.Record.FirstSlot + Local;
			Storage.ExpiryEntries[StableSlot] = {};
			FReservationSlot& Slot = Edit.Slots[Local];
			if (Slot.State != EReservationSlotState::Occupied)
			{
				continue;
			}
			if (Slot.ExpiryTick <= Tick)
			{
				FReservationStateMachine::Clear(Edit.Record, Slot, Storage.Config.MaxGeneration);
				++Storage.MaintenanceStats.ExpiredClaims;
			}
			else
			{
				Link(Storage, Resource, StableSlot, Slot);
			}
		}
	}
}
}
