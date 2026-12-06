#include "Hfsm/HfsmReadyFilter.h"

#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::HFSM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FHfsmReadyFilterTest, "NexusAI.HFSM.ReadyFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FHfsmReadyFilterTest::RunTest(const FString&)
{
	static constexpr std::size_t Capacity = FHfsmReadyFilter::MaxAgents;
	static constexpr FHfsmEventMask HighEvent = FHfsmEventMask{1} << (Capacity - 1);
	static constexpr FHfsmReadyMask Forced = 0x8100801001000102ULL;
	std::array<FHfsmEventMask, Capacity + 1> Events{};
	std::array<FHfsmEventMask, Capacity + 1> Interests{};
	TestFalse(TEXT("Reject mismatched spans"), FHfsmReadyFilter::GetReadyMask({{}, Events}).has_value());
	TestFalse(TEXT("Reject oversized spans"), FHfsmReadyFilter::GetReadyMask({Interests, Events}).has_value());
	TestTrue(TEXT("Ignore force bits outside an empty batch"), FHfsmReadyFilter::GetReadyMask({{}, {}, Forced}) == 0);

	for (std::size_t Seed = 0; Seed < Capacity; ++Seed)
	{
		FHfsmReadyMask Expected = 0;
		for (std::size_t Lane = 0; Lane < Capacity; ++Lane)
		{
			Events[Lane] = (Seed + Lane) % 4 == 0 ? HighEvent : 1;
			Interests[Lane] = (Seed ^ Lane) % 3 == 0 ? HighEvent : 0;
		}
		for (std::size_t Count = 1; Count <= Capacity; ++Count)
		{
			const std::size_t Lane = Count - 1;
			const FHfsmReadyMask Bit = FHfsmReadyMask{1} << Lane;
			if ((Events[Lane] & Interests[Lane]) != 0 || (Forced & Bit) != 0)
			{
				Expected |= Bit;
			}
			const FHfsmReadinessBatch Batch{std::span{Interests}.first(Count), std::span{Events}.first(Count), Forced};
			if (!TestTrue(TEXT("Ready mask matches ordered scalar reference"),
					FHfsmReadyFilter::GetReadyMask(Batch) == Expected))
			{
				return false;
			}
		}
	}
	return true;
}
}

#endif
