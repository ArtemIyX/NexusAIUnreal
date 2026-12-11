#include "ReservationStateMachine.h"

#include "ReservationChange.h"
#include "ReservationRecord.h"
#include "ReservationRecordEdit.h"
#include "ReservationRecordRead.h"
#include "ReservationSlot.h"

#include "NexusRuntimeSupport/NexusDiagnostics.h"

namespace Nexus::Reservations
{
FReservationChangeResult FReservationStateMachine::Apply(
	const FReservationRecordEdit& Edit, const FReservationChange& Change, const FReservationClock& Clock) noexcept
{
	const FReservationChangeResult Result = Inspect({Edit.Record, Edit.Slots}, Change, Clock);
	if (Result.bDidChange)
	{
		Commit(Edit, Change, Result, Clock.MaxGeneration);
	}
	return Result;
}

FReservationChangeResult FReservationStateMachine::Inspect(
	const FReservationRecordRead& Input, const FReservationChange& Change, const FReservationClock& Clock) noexcept
{
	if (Change.Kind == EReservationChangeKind::Claim)
	{
		return Claim(Input, Change, Clock);
	}
	if (Change.SlotIndex >= Input.Slots.size())
	{
		return {EReservationStatus::StaleHandle};
	}
	const FReservationSlot& Slot = Input.Slots[Change.SlotIndex];
	const EReservationStatus Validation = ValidateLive(Slot, Change, Clock.CurrentTick);
	if (Validation != EReservationStatus::Success)
	{
		return {Validation};
	}
	const bool bDidChange = Change.Kind == EReservationChangeKind::Release || Change.Deadline > Slot.ExpiryTick;
	return {EReservationStatus::Success, Change.SlotIndex, Change.Generation, bDidChange};
}

FReservationChangeResult FReservationStateMachine::Claim(
	const FReservationRecordRead& Input, const FReservationChange& Change, const FReservationClock& Clock) noexcept
{
	FReservationSlotIndex Free = FReservationLimits::InvalidSlotIndex;
	for (FReservationSlotIndex Index = 0; Index < Input.Slots.size(); ++Index)
	{
		const FReservationSlot& Slot = Input.Slots[Index];
		if (Slot.State == EReservationSlotState::Occupied && Slot.Owner == Change.Owner
			&& Clock.CurrentTick < Slot.ExpiryTick)
		{
			return {EReservationStatus::AlreadyOwned, Index, Slot.Generation};
		}
		if (Free == FReservationLimits::InvalidSlotIndex && Slot.State == EReservationSlotState::Free)
		{
			Free = Index;
		}
	}
	if (Free == FReservationLimits::InvalidSlotIndex)
	{
		return {Input.Record.Retired == 0 ? EReservationStatus::Full : EReservationStatus::GenerationExhausted};
	}
	const FReservationGeneration Previous = Input.Slots[Free].Generation;
	NEXUS_CHECKF(Previous < Clock.MaxGeneration, "Reservation generation exhausted");
	return {EReservationStatus::Acquired, Free, Previous + 1, true};
}

void FReservationStateMachine::Commit(const FReservationRecordEdit& Edit, const FReservationChange& Change,
	const FReservationChangeResult& Result, const FReservationGeneration MaxGeneration) noexcept
{
	NEXUS_CHECKF(
		Result.bDidChange && Result.SlotIndex < Edit.Slots.size(), "Reservation change requires an edited slot");
	FReservationSlot& Slot = Edit.Slots[Result.SlotIndex];
	switch (Change.Kind)
	{
		case EReservationChangeKind::Claim:
			Slot = {Change.Owner, Change.Deadline, Change.Priority, Result.Generation, EReservationSlotState::Occupied};
			++Edit.Record.Occupied;
			break;
		case EReservationChangeKind::Renew:
			Slot.ExpiryTick = Change.Deadline;
			break;
		case EReservationChangeKind::Release:
			Clear(Edit.Record, Slot, MaxGeneration);
			break;
	}
}

EReservationStatus FReservationStateMachine::ValidateLive(
	const FReservationSlot& Slot, const FReservationChange& Change, const FReservationTick CurrentTick) noexcept
{
	if (Slot.State != EReservationSlotState::Occupied || Slot.Generation != Change.Generation)
	{
		return EReservationStatus::StaleHandle;
	}
	if (CurrentTick >= Slot.ExpiryTick)
	{
		return EReservationStatus::Expired;
	}
	return Slot.Owner == Change.Owner ? EReservationStatus::Success : EReservationStatus::WrongOwner;
}

void FReservationStateMachine::Clear(
	FReservationRecord& Record, FReservationSlot& Slot, const FReservationGeneration MaxGeneration) noexcept
{
	NEXUS_CHECKF(Slot.State == EReservationSlotState::Occupied && Record.Occupied != 0,
		"Reservation release requires an occupied slot");
	const FReservationGeneration OldGeneration = Slot.Generation;
	Slot = {};
	Slot.Generation = OldGeneration;
	--Record.Occupied;
	if (Slot.Generation == MaxGeneration)
	{
		Slot.State = EReservationSlotState::Retired;
		++Record.Retired;
	}
}
}
