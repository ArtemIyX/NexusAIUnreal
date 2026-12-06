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
	const EReservationOwnerLookup Mode = Storage.Config.OwnerLookup;
	if (Storage.OwnerBuckets.empty() || Owners.empty() || Owners.size() > Storage.StableSlotCount
		|| (Mode == EReservationOwnerLookup::Auto && Owners.size() < FReservationOwnerIndex::MinAutomaticOwners))
	{
		RemoveMatchingOwners<false>(Storage, Owners, nullptr, bIsAudit);
		return;
	}
	const std::span<FReservationOwnerBucket> Buckets =
		std::span{Storage.OwnerBuckets}.first(FReservationOwnerIndex::BucketCount(Owners.size()));
	FReservationOwnerIndex::Build(Buckets, Owners);
	RemoveMatchingOwners<true>(Storage, Owners, FReservationOwnerIndex::SelectMatcher(Mode), bIsAudit);
}

template <bool bIndexed>
void FReservationMaintenance::RemoveMatchingOwners(FReservationStorage& Storage,
	const std::span<const FReservationOwner> Owners, const FReservationOwnerIndex::FMatch Match,
	const bool bIsAudit) noexcept
{
	const std::span<const FReservationOwnerBucket> Buckets =
		bIndexed ? std::span{Storage.OwnerBuckets}.first(FReservationOwnerIndex::BucketCount(Owners.size()))
				 : std::span<const FReservationOwnerBucket>{};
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
			const bool bIsListed = bIndexed ? FReservationOwnerIndex::Contains(Buckets, Slot.Owner, Match)
											: std::find(Owners.begin(), Owners.end(), Slot.Owner) != Owners.end();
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
