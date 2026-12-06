#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationInvalidOwnerTest, "NexusAI.Reservations.Maintenance.OwnerCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FReservationInvalidOwnerTest::RunTest(const FString&)
{
	using EStatus = EReservationStatus;
	constexpr std::uint64_t Incarnation = 31;
	constexpr FReservationKey Multi{1, 21};
	constexpr FReservationKey Exclusive{1, 22};
	constexpr FReservationOwner Old{91, 1};
	constexpr FReservationOwner Recycled{91, 2};
	constexpr FReservationOwner Other{92, 1};
	constexpr std::uint32_t Capacity = 3;
	constexpr std::uint64_t Simultaneous = 4;
	constexpr std::uint64_t Retained = 20;
	constexpr std::array<FReservationResourceDefinition, 2> Definitions{{{Multi, Capacity}, {Exclusive, 1}}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = 2;
	Config.MaxSlotsPerResource = Capacity;
	Config.MaxTotalSlots = Capacity + 1;
	Config.ExpiryWheelSize = 8;

	FReservationTable Table;
	FReservationHandle DeathAtExpiry;
	FReservationHandle NewOwner;
	FReservationHandle NaturallyExpired;
	FReservationHandle InvalidatedElsewhere;
	if (!TestTrue(TEXT("Two generations of one identity can hold distinct leases"),
			Table.Initialize(Config, Definitions) == EStatus::Success
				&& Table.TryClaim({Multi, Old, Simultaneous}, DeathAtExpiry) == EStatus::Acquired
				&& Table.TryClaim({Multi, Recycled, Retained}, NewOwner) == EStatus::Acquired
				&& Table.TryClaim({Multi, Other, Simultaneous}, NaturallyExpired) == EStatus::Acquired
				&& Table.TryClaim({Exclusive, Old, Retained}, InvalidatedElsewhere) == EStatus::Acquired))
	{
		return false;
	}
	constexpr std::array<FReservationOwner, 1> Invalidated{Old};
	FReservationResourceState State{};
	bool bHasPassed = TestTrue(TEXT("Boundary invalidation and expiry reclaim exact owners and all due slots"),
		Table.BeginTick(Simultaneous, Invalidated) == EStatus::Success
			&& Table.GetResourceState(Multi, State) == EStatus::Success && State.Occupied == 1
			&& State.Free == Capacity - 1 && Table.GetResourceState(Exclusive, State) == EStatus::Success
			&& State.Occupied == 0);
	FReservationMaintenanceStats Stats{};
	bHasPassed &= TestTrue(TEXT("Invalidation wins attribution when death coincides with the lease deadline"),
		Table.GetMaintenanceStats(Stats) == EStatus::Success && Stats.InvalidatedClaims == 2 && Stats.ExpiredClaims == 1
			&& Stats.RetiredSlots == 0);
	bHasPassed &= TestTrue(TEXT("Cleaned tokens cannot mutate the still-live new owner"),
		Table.Release({DeathAtExpiry, Old}) == EStatus::StaleHandle
			&& Table.Release({InvalidatedElsewhere, Old}) == EStatus::StaleHandle
			&& Table.Release({NaturallyExpired, Other}) == EStatus::StaleHandle
			&& Table.Renew({NewOwner, Recycled, Retained}) == EStatus::Success);
	constexpr std::array<FReservationOwner, 1> Active{Recycled};
	bHasPassed &= TestTrue(TEXT("The liveness audit retains an exact active generation"),
		Table.AuditOwners(Active) == EStatus::Success && Table.GetResourceState(Multi, State) == EStatus::Success
			&& State.Occupied == 1);
	bHasPassed &= TestTrue(TEXT("Passing a previous generation to the liveness audit cannot retain a recycled owner"),
		Table.AuditOwners(Invalidated) == EStatus::Success && Table.GetResourceState(Multi, State) == EStatus::Success
			&& State.Occupied == 0 && State.Free + State.Retired == State.Capacity
			&& Table.GetMaintenanceStats(Stats) == EStatus::Success && Stats.InvalidatedClaims == 3
			&& Stats.ExpiredClaims == 1);
	return bHasPassed;
}
}
#endif
