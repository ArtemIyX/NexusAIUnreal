#include "Reservations/ReservationTable.h"
#include "Misc/AutomationTest.h"

#include <array>
#include <limits>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Reservations::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReservationOwnerLookupTest, "NexusAI.Reservations.Maintenance.OwnerLookupParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FReservationOwnerLookupChecks
{
public:
	[[nodiscard]] static EReservationStatus Prepare(
		FReservationTable& Table, EReservationOwnerLookup Mode, FReservationIncarnation Incarnation);
	[[nodiscard]] static bool Check(FReservationTable& Reference, FReservationTable& Candidate, std::size_t ListCount);

private:
	static constexpr std::size_t Resources = 65;
	static constexpr std::size_t Capacity = 2;
	static constexpr std::size_t Slots = Resources * Capacity;
	static constexpr std::size_t Oversized = Slots + 3;
	[[nodiscard]] static FReservationOwner Owner(std::size_t Slot) noexcept;
	[[nodiscard]] static bool SameState(const FReservationTable& Left, const FReservationTable& Right);
};

FReservationOwner FReservationOwnerLookupChecks::Owner(const std::size_t Slot) noexcept
{
	// Two live generations per ID, with high ID and generation bits.
	constexpr FReservationOwnerId HighId = 0xF000000100000000ULL;
	constexpr FReservationGeneration HighGeneration = 0xE0000000U;
	return {HighId + static_cast<FReservationOwnerId>(Slot / Capacity),
		HighGeneration + static_cast<FReservationGeneration>(Slot % Capacity) + 1};
}

EReservationStatus FReservationOwnerLookupChecks::Prepare(
	FReservationTable& Table, const EReservationOwnerLookup Mode, const FReservationIncarnation Incarnation)
{
	std::array<FReservationResourceDefinition, Resources> Definitions{};
	for (std::size_t Resource = 0; Resource < Resources; ++Resource)
	{
		Definitions[Resource] = {{1, static_cast<FReservationId>(Resource + 1)}, Capacity};
	}
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.OwnerLookup = Mode;
	const EReservationStatus Status = Table.Initialize(Config, Definitions);
	if (Status != EReservationStatus::Success)
	{
		return Status;
	}
	for (std::size_t Slot = 0; Slot < Slots; ++Slot)
	{
		FReservationHandle Handle{};
		const FReservationTick Lease = Slot % 7 == 0 ? 1 : 16;
		if (Table.TryClaim({Definitions[Slot / Capacity].Key, Owner(Slot), Lease}, Handle)
			!= EReservationStatus::Acquired)
		{
			return EReservationStatus::InvalidInput;
		}
	}
	return EReservationStatus::Success;
}

bool FReservationOwnerLookupChecks::SameState(const FReservationTable& Left, const FReservationTable& Right)
{
	std::array<FReservationSlotSnapshot, Slots> LeftSlots{};
	std::array<FReservationSlotSnapshot, Slots> RightSlots{};
	std::size_t LeftCount = 0;
	std::size_t RightCount = 0;
	FReservationMaintenanceStats LeftStats{};
	FReservationMaintenanceStats RightStats{};
	if (Left.GetSnapshot(LeftSlots, LeftCount) != EReservationStatus::Success
		|| Right.GetSnapshot(RightSlots, RightCount) != EReservationStatus::Success
		|| Left.GetMaintenanceStats(LeftStats) != EReservationStatus::Success
		|| Right.GetMaintenanceStats(RightStats) != EReservationStatus::Success || LeftCount != Slots
		|| RightCount != Slots || Left.GetCurrentTick() != Right.GetCurrentTick())
	{
		return false;
	}
	for (std::size_t Slot = 0; Slot < Slots; ++Slot)
	{
		const FReservationSlotSnapshot& A = LeftSlots[Slot];
		const FReservationSlotSnapshot& B = RightSlots[Slot];
		if (A.Key != B.Key || A.ResourceIndex != B.ResourceIndex || A.SlotIndex != B.SlotIndex
			|| A.Generation != B.Generation || A.Owner != B.Owner || A.ExpiryTick != B.ExpiryTick
			|| A.Priority != B.Priority || A.State != B.State)
		{
			return false;
		}
	}
	return LeftStats.ExpiredClaims == RightStats.ExpiredClaims
		&& LeftStats.InvalidatedClaims == RightStats.InvalidatedClaims
		&& LeftStats.RetiredSlots == RightStats.RetiredSlots;
}

bool FReservationOwnerLookupChecks::Check(
	FReservationTable& Reference, FReservationTable& Candidate, const std::size_t ListCount)
{
	std::array<FReservationOwner, Oversized> Owners{};
	for (std::size_t Index = 0; Index < Owners.size(); ++Index)
	{
		Owners[Index] = Owner((Index * 17) % Slots);
		if (Index % 3 == 0)
		{
			Owners[Index].Generation = std::numeric_limits<FReservationGeneration>::max();
		}
	}
	Owners[1] = Owner(0);
	Owners[2] = Owner(0);
	if (ListCount == 128)
	{
		for (std::size_t Index = 1; Index + 1 < ListCount; ++Index)
		{
			Owners[Index] = Owner(0);
		}
	}
	const std::span<const FReservationOwner> List = std::span{Owners}.first(ListCount);
	const FReservationOwner Invalid{};
	if (Candidate.BeginTick(1, std::span{&Invalid, 1}) != EReservationStatus::InvalidInput
		|| !SameState(Reference, Candidate))
	{
		return false;
	}
	if (Reference.BeginTick(1, List) != EReservationStatus::Success
		|| Candidate.BeginTick(1, List) != EReservationStatus::Success || !SameState(Reference, Candidate))
	{
		return false;
	}
	// Reuse the scratch at a different list size and check the complementary audit behavior.
	const std::span<const FReservationOwner> Active = std::span{Owners}.subspan(3, 32);
	return Reference.AuditOwners(Active) == EReservationStatus::Success
		&& Candidate.AuditOwners(Active) == EReservationStatus::Success && SameState(Reference, Candidate)
		&& Reference.BeginTick(16) == EReservationStatus::Success
		&& Candidate.BeginTick(16) == EReservationStatus::Success && SameState(Reference, Candidate);
}

bool FReservationOwnerLookupTest::RunTest(const FString&)
{
	constexpr std::array Modes{EReservationOwnerLookup::Auto, EReservationOwnerLookup::IndexedScalar,
		EReservationOwnerLookup::Avx2, EReservationOwnerLookup::Avx512};
	constexpr std::array<std::size_t, 9> Counts{0, 1, 4, 7, 8, 9, 17, 128, 133};
	FReservationIncarnation Incarnation = 1;
	bool bPassed = true;
	for (const EReservationOwnerLookup Mode : Modes)
	{
		for (const std::size_t Count : Counts)
		{
			FReservationTable Reference;
			FReservationTable Candidate;
			const EReservationStatus Status = FReservationOwnerLookupChecks::Prepare(Candidate, Mode, Incarnation++);
			if (Status == EReservationStatus::UnsupportedConfiguration
				&& (Mode == EReservationOwnerLookup::Avx2 || Mode == EReservationOwnerLookup::Avx512))
			{
				AddInfo(
					FString::Printf(TEXT("Owner lookup mode %d is unavailable on this host"), static_cast<int>(Mode)));
				break;
			}
			const FString Case =
				FString::Printf(TEXT("Owner lookup mode %d, list count %zu"), static_cast<int>(Mode), Count);
			bPassed &= TestTrue(Case,
				Status == EReservationStatus::Success
					&& FReservationOwnerLookupChecks::Prepare(Reference, EReservationOwnerLookup::Linear, Incarnation++)
						   == EReservationStatus::Success
					&& FReservationOwnerLookupChecks::Check(Reference, Candidate, Count));
		}
	}
	return bPassed;
}
}
#endif
