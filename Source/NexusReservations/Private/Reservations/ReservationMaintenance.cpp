#include "ReservationMaintenance.h"

#include "ReservationExpiryWheel.h"
#include "ReservationInsights.h"
#include "ReservationStateMachine.h"
#include "ReservationStorage.h"

#include <algorithm>

namespace Nexus::Reservations
{
void FReservationMaintenance::RemoveOwners(
	FReservationStorage& Storage, const std::span<const FReservationOwner> Owners, const bool bIsAudit) noexcept
{
	NEXUSRESERVATIONS_SCOPE(NexusReservations_InvalidateOwners);
	for (FReservationResourceIndex Resource = 0; Resource < Storage.Keys.size(); ++Resource)
	{
		const FReservationRecordEdit Edit = Storage.Edit(Resource);
		if (Edit.Record.Occupied == 0)
		{
			continue;
		}
		for (FReservationSlotIndex Local = 0; Local < Edit.Slots.size(); ++Local)
		{
			FReservationSlot& Slot = Edit.Slots[Local];
			if (Slot.State != EReservationSlotState::Occupied)
			{
				continue;
			}
			const bool bIsListed = std::find(Owners.begin(), Owners.end(), Slot.Owner) != Owners.end();
			if (bIsListed != bIsAudit)
			{
				FReservationExpiryWheel::Unlink(Storage, Edit.Record.FirstSlot + Local);
				FReservationStateMachine::Clear(Edit.Record, Slot, Storage.Config.MaxGeneration);
				++Storage.MaintenanceStats.InvalidatedClaims;
			}
		}
	}
}
}
