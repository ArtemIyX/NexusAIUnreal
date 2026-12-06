#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationGenerationTest, "NexusAI.Reservations.Maintenance.GenerationExhaustion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationGenerationTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 41;
	constexpr FReservationKey Key{1, 24};
	constexpr FReservationOwner OldOwner{100, 1};
	constexpr FReservationOwner NextOwner{100, 2};
	constexpr std::uint32_t GenerationLimit = 2;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, 1}}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = 1;
	Config.MaxTotalSlots = 1;
	Config.MaxGeneration = GenerationLimit;
	FReservationTable Table;
	FReservationHandle Old;
	FReservationHandle Last;
	if (!TestTrue(TEXT("The reduced generation limit reaches the last valid claim without wrapping"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.TryClaim({Key, OldOwner, 1}, Old) == EStatus::Acquired
				&& Table.Release({Old, OldOwner}) == EStatus::Success
				&& Table.TryClaim({Key, NextOwner, 1}, Last) == EStatus::Acquired && Last.Generation == GenerationLimit
				&& Last.SlotIndex == Old.SlotIndex))
	{
		return false;
	}
	FReservationResourceState State{};
	FReservationHandle Output = Last;
	FReservationMaintenanceStats Stats{};
	bool bHasPassed = TestTrue(TEXT("Expiry of the final generation retires the slot and rejects all future claims"),
		Table.Release({Old, OldOwner}) == EStatus::StaleHandle && Table.BeginTick(1) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 0 && State.Free == 0
			&& State.Retired == 1 && Table.TryClaim({Key, NextOwner, 1}, Output) == EStatus::GenerationExhausted
			&& Output == Last && Table.GetMaintenanceStats(Stats) == EStatus::Success && Stats.ExpiredClaims == 1
			&& Stats.RetiredSlots == 1);
	bHasPassed &= TestTrue(TEXT("Reprovisioning with the same incarnation cannot revive a retired token"),
		Table.Initialize(Config, Definitions) != EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Retired == 1);
	Config.Incarnation += 1;
	bHasPassed &= TestTrue(TEXT("Reprovisioning with a new incarnation restores capacity while old tokens stay stale"),
		Table.Initialize(Config, Definitions) == EStatus::Success
			&& Table.GetMaintenanceStats(Stats) == EStatus::Success && Stats.RetiredSlots == 0
			&& Stats.ExpiredClaims == 0 && Table.TryClaim({Key, NextOwner, 1}, Output) == EStatus::Acquired
			&& Output.Incarnation == Config.Incarnation && Table.Release({Last, NextOwner}) == EStatus::StaleHandle);
	return bHasPassed;
}
}
#endif
