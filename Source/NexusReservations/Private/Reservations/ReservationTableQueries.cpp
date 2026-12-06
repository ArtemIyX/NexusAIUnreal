#include "Reservations/ReservationTable.h"

#include "ReservationStorage.h"
#include "ReservationValidation.h"

namespace Nexus::Reservations
{
EReservationStatus FReservationTable::GetMaintenanceStats(FReservationMaintenanceStats& OutStats) const noexcept
{
	const EReservationStatus Phase = CheckQuiescence();
	if (Phase != EReservationStatus::Success)
	{
		return Phase;
	}
	FReservationMaintenanceStats Stats = Storage->MaintenanceStats;
	for (FReservationResourceIndex Index = 0; Index < Storage->Keys.size(); ++Index)
	{
		Stats.RetiredSlots += Storage->Records[Index].Retired;
	}
	OutStats = Stats;
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::GetResourceState(
	const FReservationKey& Key, FReservationResourceState& OutState) const noexcept
{
	if (Storage == nullptr)
	{
		return EReservationStatus::NotInitialized;
	}
	if (!FReservationValidation::IsValidKey(Key))
	{
		return EReservationStatus::InvalidInput;
	}
	const FReservationResourceIndex Index = FindResource(Key);
	if (Index == FReservationLimits::InvalidResourceIndex)
	{
		return EReservationStatus::UnknownResource;
	}
	const FReservationRecord& Record = Storage->Records[Storage->LoadPublished(Index)];
	OutState = {Record.Capacity, Record.Occupied, Record.Capacity - Record.Occupied - Record.Retired, Record.Retired};
	return EReservationStatus::Success;
}

EReservationStatus FReservationTable::GetSnapshot(
	const std::span<FReservationSlotSnapshot> OutSlots, std::size_t& OutCount) const noexcept
{
	const EReservationStatus Status = CheckQuiescence();
	if (Status != EReservationStatus::Success)
	{
		return Status;
	}
	if (OutSlots.size() < Storage->StableSlotCount)
	{
		return EReservationStatus::InsufficientOutput;
	}
	std::size_t Written = 0;
	for (FReservationResourceIndex Index = 0; Index < Storage->Keys.size(); ++Index)
	{
		const std::span<const FReservationSlot> Slots = Storage->ReadSlots(Index);
		for (FReservationSlotIndex SlotIndex = 0; SlotIndex < Slots.size(); ++SlotIndex)
		{
			const FReservationSlot& Slot = Slots[SlotIndex];
			OutSlots[Written] = {Storage->Keys[Index], Index, SlotIndex, Slot.Generation, Slot.Owner, Slot.ExpiryTick,
				Slot.Priority, Slot.State};
			++Written;
		}
	}
	OutCount = Written;
	return EReservationStatus::Success;
}
}
