#include "ReservationConcurrencyTest.h"

#include <algorithm>

namespace Nexus::Reservations::Tests
{
bool FReservationConcurrencyTest::MatchClaim(const FEntry& Entry, FModel& Model) const
{
	for (std::uint32_t Index = 0; Index < ModelCapacity; ++Index)
	{
		const FReservationSlotSnapshot& Slot = Model[Index];
		if (Slot.State == EState::Occupied && Slot.Owner == Entry.Owner)
		{
			return Entry.Status == EStatus::AlreadyOwned
				&& Entry.Handle == FReservationHandle{Incarnation, 0, Index, Slot.Generation};
		}
	}
	for (std::uint32_t Index = 0; Index < ModelCapacity; ++Index)
	{
		FReservationSlotSnapshot& Slot = Model[Index];
		if (Slot.State == EState::Free)
		{
			++Slot.Generation;
			Slot.State = EState::Occupied;
			Slot.Owner = Entry.Owner;
			Slot.ExpiryTick = LeaseTicks;
			Slot.Priority = Priority;
			return Entry.Status == EStatus::Acquired
				&& Entry.Handle == FReservationHandle{Incarnation, 0, Index, Slot.Generation};
		}
	}
	return Entry.Status == EStatus::Full && Entry.Handle == FReservationHandle{};
}

bool FReservationConcurrencyTest::MatchChange(const FEntry& Entry, FModel& Model) const
{
	if (Entry.Handle.Incarnation != Incarnation || Entry.Handle.ResourceIndex != 0
		|| Entry.Handle.SlotIndex >= ModelCapacity)
	{
		return Entry.Status == EStatus::StaleHandle;
	}
	FReservationSlotSnapshot& Slot = Model[Entry.Handle.SlotIndex];
	if (Slot.State != EState::Occupied || Slot.Generation != Entry.Handle.Generation)
	{
		return Entry.Status == EStatus::StaleHandle;
	}
	if (Slot.Owner != Entry.Owner)
	{
		return Entry.Status == EStatus::WrongOwner;
	}
	if (Entry.Action == EAction::Renew)
	{
		Slot.ExpiryTick = std::max(Slot.ExpiryTick, RenewalTicks);
	}
	else
	{
		Slot.State = EState::Free;
	}
	return Entry.Status == EStatus::Success;
}

bool FReservationConcurrencyTest::MatchQuery(
	const FEntry& Entry, const std::span<const FReservationSlotSnapshot> Model) const
{
	std::uint32_t Occupied = 0;
	for (const FReservationSlotSnapshot& Slot : Model)
	{
		Occupied += static_cast<std::uint32_t>(Slot.State == EState::Occupied);
	}
	return Entry.Status == EStatus::Success && Entry.State.Capacity == Model.size() && Entry.State.Occupied == Occupied
		&& Entry.State.Free == Model.size() - Occupied && Entry.State.Retired == 0;
}

bool FReservationConcurrencyTest::MatchFinalState(const std::span<const FReservationSlotSnapshot> Model) const
{
	std::array<FReservationSlotSnapshot, SharedCapacity> Actual{};
	std::size_t Written = 0;
	if (Table.GetSnapshot(Actual, Written) != EStatus::Success || Written != Model.size())
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Written; ++Index)
	{
		const FReservationSlotSnapshot& Expected = Model[Index];
		const FReservationSlotSnapshot& Slot = Actual[Index];
		if (Slot.State != Expected.State
			|| (Slot.State == EState::Occupied
				&& (Slot.Owner != Expected.Owner || Slot.Generation != Expected.Generation
					|| Slot.Priority != Expected.Priority || Slot.ExpiryTick != Expected.ExpiryTick)))
		{
			return false;
		}
	}
	return true;
}

std::uint32_t FReservationConcurrencyTest::GetMask(const std::size_t Index) noexcept
{
	return std::uint32_t{1} << Index;
}

bool FReservationConcurrencyTest::CanOrder(const std::size_t Index, const std::uint32_t Used) const
{
	if ((Used & GetMask(Index)) != 0)
	{
		return false;
	}
	for (std::size_t Other = 0; Other < History.size(); ++Other)
	{
		if ((Used & GetMask(Other)) == 0 && History[Other].Finished < History[Index].Started)
		{
			return false;
		}
	}
	return true;
}

bool FReservationConcurrencyTest::FindLinearization(const FModel& Model, const std::uint32_t Used) const
{
	const std::span<const FReservationSlotSnapshot> Live = std::span{Model}.first(ModelCapacity);
	if (Used == GetMask(History.size()) - 1)
	{
		return MatchFinalState(Live);
	}
	for (std::size_t Index = 0; Index < History.size(); ++Index)
	{
		if (!CanOrder(Index, Used))
		{
			continue;
		}
		FModel Next = Model;
		const FEntry& Entry = History[Index];
		bool bHasMatched = false;
		switch (Entry.Action)
		{
			case EAction::Claim:
				bHasMatched = MatchClaim(Entry, Next);
				break;
			case EAction::Renew:
			case EAction::Release:
				bHasMatched = MatchChange(Entry, Next);
				break;
			case EAction::Query:
				bHasMatched = MatchQuery(Entry, Live);
				break;
		}
		if (bHasMatched && FindLinearization(Next, Used | GetMask(Index)))
		{
			return true;
		}
	}
	return false;
}
}
