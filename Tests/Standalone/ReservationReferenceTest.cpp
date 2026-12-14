#include "ReservationReferenceIntent.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <utility>
#include <vector>

namespace Nexus::Reservations::Tests
{
class FReservationReferenceTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EAction = EReservationReferenceAction;
	using EStatus = EReservationStatus;
	using EState = EReservationSlotState;
	using FIntent = FReservationReferenceIntent;
	using FHistory = std::vector<FIntent>;
	static constexpr std::uint64_t Incarnation = 101;
	static constexpr std::uint64_t MaxLease = 16;
	static constexpr std::size_t HistoryLength = 4096;
	static constexpr std::size_t TokenCount = 12;
	static constexpr std::size_t MultiSlots = 5;
	static constexpr std::array<FReservationKey, 3> Keys{{{1, 21}, {2, 1}, {2, 2}}};
	static constexpr std::array<std::uint32_t, 2> Capacities{1, MultiSlots};
	static constexpr std::size_t SlotCount = Capacities[0] + Capacities[1];

	[[nodiscard]] static bool Replay(const FHistory& History, std::uint64_t& OutHash, std::size_t& OutFailure);
	[[nodiscard]] static FIntent GenerateIntent(std::mt19937& Random);
	static void PrintFailure(FHistory History, unsigned Seed);
	[[nodiscard]] bool Prepare();
	[[nodiscard]] bool Apply(const FIntent& Intent);
	[[nodiscard]] bool CompareState();
	[[nodiscard]] bool CompareResourceAndSlots(std::size_t Resource, std::span<const FReservationSlotSnapshot> Actual);
	[[nodiscard]] EStatus Claim(const FIntent& Intent, FReservationHandle& Out);
	[[nodiscard]] EStatus Change(const FIntent& Intent, const FReservationHandle& Handle);
	static void Remove(FReservationSlotSnapshot& Slot);
	void Advance(const FIntent& Intent);
	void Mix(std::uint64_t Value) noexcept;

	FReservationTable Table;
	std::array<std::array<FReservationSlotSnapshot, MultiSlots>, Capacities.size()> Slots{};
	std::array<FReservationHandle, TokenCount> Tokens{};
	std::uint64_t Tick = 0;
	std::uint64_t Hash = 14695981039346656037ULL;
};

bool FReservationReferenceTest::Prepare()
{
	constexpr std::array<FReservationResourceDefinition, 2> OutOfOrder{{
		{Keys[1], Capacities[1]},
		{Keys[0], Capacities[0]},
	}};
	FReservationConfig Config;
	Config.Incarnation = Incarnation;
	Config.MaxResources = static_cast<std::uint32_t>(Capacities.size());
	Config.MaxSlotsPerResource = MultiSlots;
	Config.MaxTotalSlots = SlotCount;
	Config.MaxLeaseTicks = MaxLease;
	return Table.Initialize(Config, OutOfOrder) == EStatus::Success;
}

FReservationReferenceTest::EStatus FReservationReferenceTest::Claim(const FIntent& Intent, FReservationHandle& Out)
{
	if (Intent.Ticks == 0 || Intent.Ticks > MaxLease)
	{
		return EStatus::InvalidInput;
	}
	if (Intent.Resource >= Capacities.size())
	{
		return EStatus::UnknownResource;
	}
	const std::uint32_t Capacity = Capacities[Intent.Resource];
	std::array<FReservationSlotSnapshot, MultiSlots>& Resource = Slots[Intent.Resource];
	for (std::uint32_t Index = 0; Index < Capacity; ++Index)
	{
		const FReservationSlotSnapshot& Slot = Resource[Index];
		if (Slot.State == EState::Occupied && Slot.Owner == Intent.Owner)
		{
			Out = {Incarnation, Intent.Resource, Index, Slot.Generation};
			return EStatus::AlreadyOwned;
		}
	}
	for (std::uint32_t Index = 0; Index < Capacity; ++Index)
	{
		FReservationSlotSnapshot& Slot = Resource[Index];
		if (Slot.State == EState::Free)
		{
			Slot.State = EState::Occupied;
			Slot.Owner = Intent.Owner;
			Slot.Priority = Intent.Priority;
			Slot.ExpiryTick = Tick + Intent.Ticks;
			++Slot.Generation;
			Out = {Incarnation, Intent.Resource, Index, Slot.Generation};
			return EStatus::Acquired;
		}
	}
	return EStatus::Full;
}

void FReservationReferenceTest::Remove(FReservationSlotSnapshot& Slot)
{
	Slot.State = EState::Free;
	Slot.Owner = {};
	Slot.ExpiryTick = 0;
	Slot.Priority = 0;
}

FReservationReferenceTest::EStatus FReservationReferenceTest::Change(
	const FIntent& Intent, const FReservationHandle& Handle)
{
	if (Handle.Incarnation != Incarnation || Handle.ResourceIndex >= Capacities.size()
		|| Handle.SlotIndex >= Capacities[Handle.ResourceIndex])
	{
		return EStatus::StaleHandle;
	}
	FReservationSlotSnapshot& Slot = Slots[Handle.ResourceIndex][Handle.SlotIndex];
	if (Slot.State != EState::Occupied || Slot.Generation != Handle.Generation)
	{
		return EStatus::StaleHandle;
	}
	if (Slot.Owner != Intent.Owner)
	{
		return EStatus::WrongOwner;
	}
	if (Intent.Action == EAction::Release)
	{
		Remove(Slot);
	}
	else
	{
		Slot.ExpiryTick = std::max(Slot.ExpiryTick, Tick + Intent.Ticks);
	}
	return EStatus::Success;
}

void FReservationReferenceTest::Advance(const FIntent& Intent)
{
	Tick += Intent.Ticks;
	for (std::array<FReservationSlotSnapshot, MultiSlots>& Resource : Slots)
	{
		for (FReservationSlotSnapshot& Slot : Resource)
		{
			const bool bIsInvalidated = Intent.Action == EAction::Invalidate && Slot.Owner == Intent.Owner;
			if (Slot.State == EState::Occupied && (Slot.ExpiryTick <= Tick || bIsInvalidated))
			{
				Remove(Slot);
			}
		}
	}
}

bool FReservationReferenceTest::Apply(const FIntent& Intent)
{
	EStatus Actual = EStatus::Success;
	EStatus Expected = EStatus::Success;
	const FReservationHandle Token = Tokens[Intent.Token];
	switch (Intent.Action)
	{
		case EAction::Claim:
		{
			FReservationHandle ActualToken = Token;
			FReservationHandle ExpectedToken = Token;
			Expected = Claim(Intent, ExpectedToken);
			Actual = Table.TryClaim({Keys[Intent.Resource], Intent.Owner, Intent.Ticks, Intent.Priority}, ActualToken);
			if (ActualToken != ExpectedToken)
			{
				return false;
			}
			Tokens[Intent.Token] = ExpectedToken;
			break;
		}
		case EAction::Renew:
			Expected = Change(Intent, Token);
			Actual = Table.Renew({Token, Intent.Owner, Intent.Ticks});
			break;
		case EAction::Release:
			Expected = Change(Intent, Token);
			Actual = Table.Release({Token, Intent.Owner});
			break;
		case EAction::Advance:
			Advance(Intent);
			Actual = Table.BeginTick(Tick);
			break;
		case EAction::Invalidate:
			Advance(Intent);
			Actual = Table.BeginTick(Tick, std::span{&Intent.Owner, 1});
			break;
	}
	Mix(static_cast<std::uint64_t>(Actual));
	return Actual == Expected && Table.GetCurrentTick() == Tick && CompareState();
}

bool FReservationReferenceTest::CompareResourceAndSlots(
	const std::size_t Resource, const std::span<const FReservationSlotSnapshot> Actual)
{
	std::uint32_t Occupied = 0;
	for (std::size_t Slot = 0; Slot < Actual.size(); ++Slot)
	{
		const FReservationSlotSnapshot& Found = Actual[Slot];
		const FReservationSlotSnapshot& Expected = Slots[Resource][Slot];
		if (Found.Key != Keys[Resource] || Found.ResourceIndex != Resource || Found.SlotIndex != Slot
			|| Found.State != Expected.State)
		{
			return false;
		}
		Mix(Found.Key.Kind);
		Mix(Found.Key.Id);
		Mix(Found.SlotIndex);
		Mix(static_cast<std::uint64_t>(Found.State));
		if (Found.State == EState::Occupied)
		{
			if (Found.Owner != Expected.Owner || Found.ExpiryTick != Expected.ExpiryTick
				|| Found.Priority != Expected.Priority || Found.Generation != Expected.Generation)
			{
				return false;
			}
			++Occupied;
			Mix(Found.Owner.Id);
			Mix(Found.Owner.Generation);
			Mix(Found.ExpiryTick);
			Mix(Found.Generation);
			Mix(static_cast<std::uint64_t>(Found.Priority));
		}
	}
	FReservationResourceState State{};
	return Table.GetResourceState(Keys[Resource], State) == EStatus::Success && State.Capacity == Capacities[Resource]
		&& State.Occupied == Occupied && State.Free == State.Capacity - Occupied && State.Retired == 0;
}

bool FReservationReferenceTest::CompareState()
{
	std::array<FReservationSlotSnapshot, SlotCount> Actual{};
	std::size_t Count = 0;
	if (Table.GetSnapshot(Actual, Count) != EStatus::Success || Count != SlotCount)
	{
		return false;
	}
	const std::span<const FReservationSlotSnapshot> View{Actual};
	return CompareResourceAndSlots(0, View.first(Capacities[0]))
		&& CompareResourceAndSlots(1, View.subspan(Capacities[0]));
}

void FReservationReferenceTest::Mix(const std::uint64_t Value) noexcept
{
	constexpr std::uint64_t Prime = 1099511628211ULL;
	Hash = (Hash ^ Value) * Prime;
}

FReservationReferenceTest::FIntent FReservationReferenceTest::GenerateIntent(std::mt19937& Random)
{
	constexpr std::size_t WeightCount = 10;
	constexpr std::array<EAction, WeightCount> WeightedActions{EAction::Claim, EAction::Claim, EAction::Claim,
		EAction::Claim, EAction::Claim, EAction::Renew, EAction::Renew, EAction::Release, EAction::Advance,
		EAction::Invalidate};
	const EAction Action = WeightedActions[Random() % WeightedActions.size()];
	constexpr std::uint64_t Owners = 5;
	constexpr std::uint32_t Generations = 2;
	constexpr std::uint64_t AdvanceWindow = 5;
	constexpr std::int32_t Priorities = 17;
	const std::uint64_t Ticks = Action == EAction::Advance || Action == EAction::Invalidate
								  ? Random() % AdvanceWindow
								  : (Action == EAction::Renew ? 1 + Random() % MaxLease : Random() % (MaxLease + 2));
	return {Action, static_cast<std::uint32_t>(Random() % Keys.size()),
		{1 + Random() % Owners, static_cast<std::uint32_t>(1 + Random() % Generations)}, Random() % TokenCount, Ticks,
		static_cast<std::int32_t>(Random() % Priorities) - Priorities / 2};
}

bool FReservationReferenceTest::Replay(const FHistory& History, std::uint64_t& OutHash, std::size_t& OutFailure)
{
	FReservationReferenceTest Fixture;
	if (!Fixture.Prepare())
	{
		OutFailure = 0;
		return false;
	}
	for (std::size_t Index = 0; Index < History.size(); ++Index)
	{
		if (!Fixture.Apply(History[Index]))
		{
			OutFailure = Index;
			return false;
		}
	}
	OutHash = Fixture.Hash;
	return true;
}

void FReservationReferenceTest::PrintFailure(FHistory History, const unsigned Seed)
{
	std::uint64_t HashValue = 0;
	std::size_t Failure = 0;
	if (!Replay(History, HashValue, Failure) && History.size() > Failure + 1)
	{
		History.resize(Failure + 1);
	}
	for (std::size_t Width = History.size() / 2; Width > 0; Width /= 2)
	{
		for (std::size_t Index = 0; Index < History.size();)
		{
			FHistory Candidate = History;
			using FDistance = FHistory::difference_type;
			const FDistance First = static_cast<FDistance>(Index);
			const FDistance Last = static_cast<FDistance>(std::min(Index + Width, History.size()));
			Candidate.erase(Candidate.begin() + First, Candidate.begin() + Last);
			if (!Replay(Candidate, HashValue, Failure))
			{
				History = std::move(Candidate);
			}
			else
			{
				Index += Width;
			}
		}
	}
	std::fprintf(stderr, "Reservation mismatch, seed 0x%X, reduced history (%zu operations):\n", Seed, History.size());
	for (const FIntent& Intent : History)
	{
		std::fprintf(stderr, "%u resource=%u owner=%llu:%u token=%zu ticks=%llu priority=%d\n",
			static_cast<unsigned>(Intent.Action), Intent.Resource, static_cast<unsigned long long>(Intent.Owner.Id),
			Intent.Owner.Generation, Intent.Token, static_cast<unsigned long long>(Intent.Ticks), Intent.Priority);
	}
}

bool FReservationReferenceTest::Run()
{
	constexpr std::array<unsigned, 4> Seeds{0xA10701, 0xA10703, 0xC10711, 0xE10717};
	for (const unsigned Seed : Seeds)
	{
		std::mt19937 Random{Seed};
		FHistory History;
		History.reserve(HistoryLength);
		for (std::size_t Index = 0; Index < HistoryLength; ++Index)
		{
			History.push_back(GenerateIntent(Random));
		}
		std::uint64_t First = 0;
		std::uint64_t Second = 0;
		std::size_t Failure = 0;
		if (!Replay(History, First, Failure) || !Replay(History, Second, Failure))
		{
			PrintFailure(History, Seed);
			return false;
		}
		if (First != Second)
		{
			std::fprintf(stderr, "Reservation state hash changed on replay for seed 0x%X\n", Seed);
			return false;
		}
		std::printf("Reservation reference seed 0x%X, %zu operations, canonical hash %016llx\n", Seed, History.size(),
			static_cast<unsigned long long>(First));
	}
	return true;
}
}

int main()
{
	return Nexus::Reservations::Tests::FReservationReferenceTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
