#include "ReservationStateMachine.h"

#include "ReservationChange.h"
#include "ReservationRecord.h"
#include "ReservationRecordEdit.h"
#include "ReservationSlot.h"

#include <cassert>

namespace Nexus::Reservations
{
FReservationChangeResult FReservationStateMachine::Apply(
	const FReservationRecordEdit& Edit, const FReservationChange& Change, const FReservationClock& Clock) noexcept
{
	if (Change.Kind == EReservationChangeKind::Claim)
	{
		return Claim(Edit, Change, Clock);
	}
	if (Change.SlotIndex >= Edit.Slots.size())
	{
		return {EReservationStatus::StaleHandle};
	}
	FReservationSlot& Slot = Edit.Slots[Change.SlotIndex];
	const EReservationStatus Validation = ValidateLive(Slot, Change, Clock.CurrentTick);
	if (Validation != EReservationStatus::Success)
	{
		return {Validation};
	}
	if (Change.Kind == EReservationChangeKind::Release)
	{
		Clear(Edit.Record, Slot, Clock.MaxGeneration);
		return {EReservationStatus::Success, Change.SlotIndex, Change.Generation, true};
	}
	if (Change.Deadline <= Slot.ExpiryTick)
	{
		return {};
	}
	Slot.ExpiryTick = Change.Deadline;
	return {EReservationStatus::Success, Change.SlotIndex, Change.Generation, true};
}

FReservationChangeResult FReservationStateMachine::Claim(
	const FReservationRecordEdit& Edit, const FReservationChange& Change, const FReservationClock& Clock) noexcept
{
	FReservationSlotIndex Free = FReservationLimits::InvalidSlotIndex;
	for (FReservationSlotIndex Index = 0; Index < Edit.Slots.size(); ++Index)
	{
		const FReservationSlot& Slot = Edit.Slots[Index];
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
		return {Edit.Record.Retired == 0 ? EReservationStatus::Full : EReservationStatus::GenerationExhausted};
	}
	FReservationSlot& Slot = Edit.Slots[Free];
	assert(Slot.Generation < Clock.MaxGeneration);
	++Slot.Generation;
	Slot.Owner = Change.Owner;
	Slot.ExpiryTick = Change.Deadline;
	Slot.Priority = Change.Priority;
	Slot.State = EReservationSlotState::Occupied;
	++Edit.Record.Occupied;
	return {EReservationStatus::Acquired, Free, Slot.Generation, true};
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
	assert(Slot.State == EReservationSlotState::Occupied && Record.Occupied != 0);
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
