#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationProvisioningTest, "NexusAI.Reservations.Provisioning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationProvisioningTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 17;
	constexpr std::uint32_t Exclusive = 1;
	constexpr std::uint32_t MultiSlot = 5;
	constexpr std::uint32_t SlotCount = Exclusive + MultiSlot;
	constexpr FReservationKey FirstKey{1, 21};
	constexpr FReservationKey SecondKey{2, 1};
	constexpr std::array<FReservationResourceDefinition, 2> Reversed{{
		{SecondKey, MultiSlot},
		{FirstKey, Exclusive},
	}};
	constexpr std::array<FReservationResourceDefinition, 2> Duplicate{{
		{FirstKey, Exclusive},
		{FirstKey, MultiSlot},
	}};
	constexpr std::array<FReservationResourceDefinition, 1> InvalidKey{{{{}, Exclusive}}};
	constexpr std::array<FReservationResourceDefinition, 1> ZeroCapacity{{{FirstKey, 0}}};

	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = static_cast<std::uint32_t>(Reversed.size());
	Config.MaxSlotsPerResource = MultiSlot;
	Config.MaxTotalSlots = SlotCount;
	Config.MaxLeaseTicks = 64;
	Config.MaxGeneration = std::numeric_limits<std::uint32_t>::max();
	Config.ExpiryWheelSize = 8;
	FReservationTable Table;
	bool bHasPassed =
		TestTrue(TEXT("Duplicate keys, invalid keys and zero capacities reject without publishing storage"),
			Table.Initialize(Config, Duplicate) != EStatus::Success
				&& Table.Initialize(Config, InvalidKey) != EStatus::Success
				&& Table.Initialize(Config, ZeroCapacity) != EStatus::Success && Table.GetResourceCount() == 0
				&& Table.GetSlotCount() == 0);

	FReservationConfig Tight = Config;
	Tight.MaxTotalSlots = SlotCount - 1;
	bHasPassed &= TestTrue(TEXT("Total slot bounds reject before the table is usable"),
		Table.Initialize(Tight, Reversed) != EStatus::Success && Table.GetResourceCount() == 0);
	Tight = Config;
	Tight.MaxResources = 1;
	bHasPassed &= TestTrue(TEXT("Resource count bounds reject before publishing"),
		Table.Initialize(Tight, Reversed) != EStatus::Success && Table.GetResourceCount() == 0);

	if (!TestTrue(TEXT("A failed initialization can retry with the full supported provisioning"),
			Table.Initialize(Config, Reversed) == EStatus::Success && Table.GetResourceCount() == Reversed.size()
				&& Table.GetSlotCount() == SlotCount))
	{
		return false;
	}
	FReservationResourceState State{};
	bHasPassed &= TestTrue(TEXT("A six-slot table includes an empty resource above four slots"),
		Table.GetResourceState(SecondKey, State) == EStatus::Success && State.Capacity == MultiSlot
			&& State.Occupied == 0 && State.Free == MultiSlot && State.Retired == 0);
	constexpr FReservationOwner Owner{100, 1};
	FReservationHandle Claim;
	bHasPassed &= TestTrue(TEXT("Canonical resource indices and the first free slot follow key order"),
		Table.TryClaim({FirstKey, Owner, 1}, Claim) == EStatus::Acquired && Claim.ResourceIndex == 0
			&& Claim.SlotIndex == 0 && Claim.Incarnation == Incarnation);

	const FReservationResourceState Prior = State;
	constexpr FReservationKey Unknown{2, 2};
	std::array<FReservationSlotSnapshot, 1> Short{};
	Short[0].Key = SecondKey;
	std::size_t Written = SlotCount;
	bHasPassed &= TestTrue(TEXT("Rejected queries and undersized snapshots preserve caller outputs"),
		Table.GetResourceState(Unknown, State) == EStatus::UnknownResource && State.Capacity == Prior.Capacity
			&& State.Occupied == Prior.Occupied && State.Free == Prior.Free && State.Retired == Prior.Retired
			&& Table.GetSnapshot(Short, Written) == EStatus::InsufficientOutput && Written == SlotCount
			&& Short[0].Key == SecondKey);
	FReservationTable Empty;
	Config.Incarnation = Incarnation + 1;
	bHasPassed &= TestTrue(TEXT("Empty tables provide a usable zero-resource configuration"),
		Empty.Initialize(Config, {}) == EStatus::Success && Empty.GetResourceCount() == 0 && Empty.GetSlotCount() == 0
			&& Empty.GetResourceState(FirstKey, State) == EStatus::UnknownResource);
	return bHasPassed;
}
}
#endif
