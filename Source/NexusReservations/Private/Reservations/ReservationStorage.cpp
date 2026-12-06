#include "ReservationStorage.h"

namespace Nexus::Reservations
{
FReservationRecordEdit FReservationStorage::Edit(const FReservationResourceIndex Index) noexcept
{
	FReservationRecord& Record = Records[Index];
	return {Record, std::span{Slots}.subspan(Record.FirstSlot, Record.Capacity)};
}

std::span<const FReservationSlot> FReservationStorage::ReadSlots(const FReservationResourceIndex Index) const noexcept
{
	const FReservationRecord& Record = Records[Index];
	return std::span{Slots}.subspan(Record.FirstSlot, Record.Capacity);
}
}
