#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationTickBoundaryTest, "NexusAI.Reservations.Maintenance.TickBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationTickBoundaryTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t TickMax = std::numeric_limits<std::uint64_t>::max();
	constexpr std::uint64_t LastFiniteAdvance = TickMax - 2;
	constexpr FReservationKey Key{1, 24};
	constexpr FReservationOwner Owner{100, 1};
	constexpr std::array<FReservationResourceDefinition, 1> Definitions{{{Key, 1}}};
	FReservationConfig Config;
	Config.Incarnation = 37;
	Config.MaxResources = 1;
	Config.MaxSlotsPerResource = 1;
	Config.MaxTotalSlots = 1;
	Config.MaxLeaseTicks = TickMax;
	Config.ExpiryWheelSize = 8;

	FReservationTable Table;
	FReservationHandle Token;
	if (!TestTrue(TEXT("Advance to the integer limit and allow an exactly representable deadline"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.BeginTick(LastFiniteAdvance) == EStatus::Success
				&& Table.TryClaim({Key, Owner, 2}, Token) == EStatus::Acquired))
	{
		return false;
	}
	FReservationHandle Sentinel = Token;
	bool bHasPassed = TestTrue(TEXT("Overflow and backwards time preserve the current tick and lease"),
		Table.TryClaim({Key, Owner, 3}, Sentinel) == EStatus::InvalidInput && Sentinel == Token
			&& Table.Renew({Token, Owner, 3}) == EStatus::InvalidInput
			&& Table.BeginTick(LastFiniteAdvance - 1) == EStatus::InvalidInput
			&& Table.GetCurrentTick() == LastFiniteAdvance);
	FReservationResourceState State{};
	bHasPassed &= TestTrue(TEXT("A deadline at UINT64_MAX expires without wrapping"),
		Table.BeginTick(TickMax - 1) == EStatus::Success && Table.GetResourceState(Key, State) == EStatus::Success
			&& State.Occupied == 1 && Table.BeginTick(TickMax) == EStatus::Success
			&& Table.GetResourceState(Key, State) == EStatus::Success && State.Occupied == 0
			&& Table.TryClaim({Key, Owner, 1}, Sentinel) == EStatus::InvalidInput && Sentinel == Token);
	return bHasPassed;
}
}
#endif
