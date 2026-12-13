#include "ReservationStorage.h"

namespace Nexus::Reservations
{
FReservationRecordEdit FReservationStorage::Edit(const FReservationResourceIndex Index) noexcept
{
	FReservationRecord& Record = Records[Index];
	return {Record, std::span{Slots}.subspan(Record.FirstSlot, Record.Capacity)};
}

FReservationRecordRead FReservationStorage::Read(const FReservationResourceIndex Index) const noexcept
{
	return {Records[Index], ReadSlots(Index)};
}

FReservationResourceIndex FReservationStorage::LoadPublished(const FReservationResourceIndex Resource) const noexcept
{
	return Published.empty() ? Resource : Published[Resource].load(std::memory_order_acquire);
}

std::span<const FReservationSlot> FReservationStorage::ReadSlots(const FReservationResourceIndex Index) const noexcept
{
	const FReservationRecord& Record = Records[Index];
	return std::span{Slots}.subspan(Record.FirstSlot, Record.Capacity);
}
} // namespace Nexus::Reservations
