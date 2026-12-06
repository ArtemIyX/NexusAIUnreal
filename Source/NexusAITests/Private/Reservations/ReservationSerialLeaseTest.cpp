#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationSerialLeaseTest, "NexusAI.Reservations.Serial.LeaseLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationSerialLeaseTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 19;
	constexpr FReservationKey Key{2, 123};
	constexpr FReservationKey Unknown{2, 124};
	constexpr FReservationOwner FirstOwner{81, 1};
	constexpr FReservationOwner SecondOwner{82, 1};
	constexpr FReservationOwner ThirdOwner{83, 1};
	constexpr std::uint32_t Capacity = 2;
	constexpr std::uint64_t Lease = 16;
	constexpr std::int32_t Priority = -12;
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, Capacity}}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity;
	Config.MaxLeaseTicks = 64;
	Config.MaxGeneration = std::numeric_limits<std::uint32_t>::max();
	Config.ExpiryWheelSize = 8;

	FReservationTable Table;
	FReservationHandle First;
	FReservationHandle Second;
	if (!TestTrue(TEXT("Provision and claim both fixed slots"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.TryClaim({Key, FirstOwner, Lease, Priority}, First) == EStatus::Acquired
				&& Table.TryClaim({Key, SecondOwner, Lease}, Second) == EStatus::Acquired && First.SlotIndex == 0
				&& Second.SlotIndex == 1))
	{
		return false;
	}

	FReservationHandle Out = Second;
	bool bHasPassed = TestTrue(TEXT("Duplicate ownership at capacity returns exactly the original token"),
		Table.TryClaim({Key, FirstOwner, Lease * 2, Priority + 1}, Out) == EStatus::AlreadyOwned && Out == First);
	std::array<FReservationSlotSnapshot, Capacity> Snapshot{};
	std::size_t Count = 0;
	bHasPassed &= TestTrue(TEXT("Duplicate ownership preserves priority, deadline and occupancy"),
		Table.GetSnapshot(Snapshot, Count) == EStatus::Success && Count == Capacity && Snapshot[0].Owner == FirstOwner
			&& Snapshot[0].ExpiryTick == Lease && Snapshot[0].Priority == Priority);
	bHasPassed &= TestTrue(TEXT("Full, unknown and invalid claims preserve the output handle"),
		Table.TryClaim({Key, ThirdOwner, Lease}, Out) == EStatus::Full && Out == First
			&& Table.TryClaim({Unknown, ThirdOwner, Lease}, Out) == EStatus::UnknownResource && Out == First
			&& Table.TryClaim({Key, ThirdOwner, 0}, Out) == EStatus::InvalidInput && Out == First);
	bHasPassed &= TestTrue(TEXT("Wrong-owner operations cannot mutate either live claim"),
		Table.Renew({First, SecondOwner, Lease}) == EStatus::WrongOwner
			&& Table.Release({First, SecondOwner}) == EStatus::WrongOwner);
	bHasPassed &= TestTrue(TEXT("A renewal extends and a shorter renewal cannot shorten the deadline"),
		Table.Renew({First, FirstOwner, Lease * 2}) == EStatus::Success
			&& Table.Renew({First, FirstOwner, Lease}) == EStatus::Success
			&& Table.GetSnapshot(Snapshot, Count) == EStatus::Success && Snapshot[0].ExpiryTick == Lease * 2);
	bHasPassed &= TestTrue(TEXT("Release frees only the requested slot and a repeated release is stale"),
		Table.Release({First, FirstOwner}) == EStatus::Success
			&& Table.Release({First, FirstOwner}) == EStatus::StaleHandle
			&& Table.GetSnapshot(Snapshot, Count) == EStatus::Success && Snapshot[1].Owner == SecondOwner);

	FReservationHandle Replacement;
	bHasPassed &= TestTrue(TEXT("Lowest slot reuse advances the generation and keeps replacement ownership"),
		Table.TryClaim({Key, ThirdOwner, Lease}, Replacement) == EStatus::Acquired
			&& Replacement.SlotIndex == First.SlotIndex && Replacement.Generation > First.Generation
			&& Table.Renew({First, FirstOwner, Lease}) == EStatus::StaleHandle
			&& Table.Release({First, FirstOwner}) == EStatus::StaleHandle);
	FReservationTable Other;
	Config.Incarnation += 1;
	bHasPassed &= TestTrue(TEXT("A valid handle from a different incarnation cannot affect the table"),
		Other.Initialize(Config, Definitions) == EStatus::Success
			&& Other.Release({Second, SecondOwner}) == EStatus::StaleHandle);
	return bHasPassed;
}
}
#endif
