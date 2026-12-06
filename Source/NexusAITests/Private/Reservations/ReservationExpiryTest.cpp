#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationExpiryTest, "NexusAI.Reservations.Maintenance.Expiry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationExpiryTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 29;
	constexpr FReservationKey Key{2, 41};
	constexpr FReservationOwner OldOwner{31, 1};
	constexpr FReservationOwner CurrentOwner{32, 1};
	constexpr FReservationOwner DueOwner{33, 1};
	constexpr std::uint32_t Capacity = 2;
	constexpr std::uint32_t Wheel = 8;
	constexpr std::uint64_t OldDeadline = 2;
	constexpr std::uint64_t DueDeadline = 4;
	constexpr std::uint64_t ReplacementLease = Wheel * 2 + 1;
	constexpr std::uint64_t LatestDeadline = OldDeadline + ReplacementLease + 1;
	constexpr std::uint64_t LargeJump = 1'000'000;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, Capacity}}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity;
	Config.ExpiryWheelSize = Wheel;
	Config.MaxLeaseTicks = LargeJump;

	FReservationTable Table;
	FReservationHandle Old;
	FReservationHandle Current;
	FReservationHandle Due;
	if (!TestTrue(TEXT("Reuse the original slot with a lease longer than the wheel horizon"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.TryClaim({Key, OldOwner, OldDeadline}, Old) == EStatus::Acquired
				&& Table.Release({Old, OldOwner}) == EStatus::Success
				&& Table.TryClaim({Key, CurrentOwner, ReplacementLease}, Current) == EStatus::Acquired
				&& Current.SlotIndex == Old.SlotIndex && Current.Generation != Old.Generation
				&& Table.TryClaim({Key, DueOwner, DueDeadline}, Due) == EStatus::Acquired))
	{
		return false;
	}
	FReservationResourceState State{};
	bool bHasPassed = TestTrue(TEXT("The old deadline cannot expire a replacement token"),
		Table.BeginTick(OldDeadline) == EStatus::Success && Table.GetResourceState(Key, State) == EStatus::Success
			&& State.Occupied == Capacity && Table.Release({Old, OldOwner}) == EStatus::StaleHandle);
	bHasPassed &= TestTrue(TEXT("Repeated renewals maintain one current deadline and preserve it on shorter renewal"),
		Table.Renew({Current, CurrentOwner, ReplacementLease}) == EStatus::Success
			&& Table.Renew({Current, CurrentOwner, ReplacementLease + 1}) == EStatus::Success
			&& Table.Renew({Current, CurrentOwner, 1}) == EStatus::Success);
	bHasPassed &= TestTrue(TEXT("A lease is live before its exact deadline and expires at equality"),
		Table.BeginTick(DueDeadline - 1) == EStatus::Success && Table.GetResourceState(Key, State) == EStatus::Success
			&& State.Occupied == Capacity && Table.BeginTick(DueDeadline) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 1
			&& Table.Renew({Due, DueOwner, 1}) == EStatus::StaleHandle);
	bHasPassed &= TestTrue(TEXT("Forward jumps past the wheel horizon preserve a lease until the absolute deadline"),
		Table.BeginTick(LatestDeadline - 1) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 1
			&& Table.BeginTick(LatestDeadline) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 0);

	FReservationHandle PostWrap;
	bHasPassed &= TestTrue(TEXT("A large tick jump recovers a live slot and exposes the same free capacity"),
		Table.TryClaim({Key, DueOwner, Wheel}, PostWrap) == EStatus::Acquired
			&& Table.BeginTick(LargeJump) == EStatus::Success && Table.GetResourceState(Key, State) == EStatus::Success
			&& State.Free == Capacity && State.Retired == 0
			&& Table.Release({PostWrap, DueOwner}) == EStatus::StaleHandle);
	return bHasPassed;
}
}
#endif
