#include "ReservationMaintenance.h"

#include "ReservationStateMachine.h"
#include "ReservationStorage.h"

#include <algorithm>

namespace Nexus::Reservations
{
void FReservationMaintenance::Expire(FReservationStorage& Storage, const FReservationTick Tick) noexcept
{
	for (FReservationResourceIndex Resource = 0; Resource < Storage.Records.size(); ++Resource)
	{
		const FReservationRecordEdit Edit = Storage.Edit(Resource);
		for (FReservationSlot& Slot : Edit.Slots)
		{
			if (Slot.State == EReservationSlotState::Occupied && Tick >= Slot.ExpiryTick)
			{
				FReservationStateMachine::Clear(Edit.Record, Slot, Storage.Config.MaxGeneration);
			}
		}
	}
}

void FReservationMaintenance::RemoveOwners(
	FReservationStorage& Storage, const std::span<const FReservationOwner> Owners, const bool bIsAudit) noexcept
{
	for (FReservationResourceIndex Resource = 0; Resource < Storage.Records.size(); ++Resource)
	{
		const FReservationRecordEdit Edit = Storage.Edit(Resource);
		for (FReservationSlot& Slot : Edit.Slots)
		{
			if (Slot.State != EReservationSlotState::Occupied)
			{
				continue;
			}
			const bool bIsListed = std::find(Owners.begin(), Owners.end(), Slot.Owner) != Owners.end();
			if (bIsListed != bIsAudit)
			{
				FReservationStateMachine::Clear(Edit.Record, Slot, Storage.Config.MaxGeneration);
			}
		}
	}
}
}
