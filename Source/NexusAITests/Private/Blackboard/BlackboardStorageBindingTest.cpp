#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardStorageBindingTest, "NexusAI.Blackboard.Storage.Binding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardStorageBindingTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::size_t Stride = FBlackboardAbi::StrideAlignment;
	constexpr std::byte Sentinel{0xD5};
	constexpr std::array<FBlackboardKeyDefinition, 1> Schema{{
		{"Count", EBlackboardValueType::Int32, std::int32_t{42}, Producer},
	}};

	FBlackboardLayout Layout;
	TBlackboardKey<std::int32_t> Key;
	if (!TestTrue(TEXT("Prepare and resolve the binding test schema"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Layout.Resolve("Count", Key) == EBlackboardAccessError::None))
	{
		return false;
	}

	FBlackboardBoard Board;
	std::array<std::byte, Stride> Exact{};
	FBlackboardLayout Unprepared;
	Exact.fill(Sentinel);
	const std::array<std::byte, Stride> Untouched = Exact;
	bool bHasPassed = TestTrue(TEXT("Unprepared layout and short span do not initialize or write"),
		Board.Initialize(Unprepared, Exact) == EBlackboardAccessError::UnpreparedLayout && Exact == Untouched
			&& Board.Initialize(Layout, std::span{Exact}.first(Stride - 1))
				   == EBlackboardAccessError::InsufficientStorage
			&& Exact == Untouched && Board.Reset() == EBlackboardAccessError::UninitializedBoard);
	if (!TestTrue(TEXT("Exact storage receives the full default block"),
			Board.Initialize(Layout, Exact) == EBlackboardAccessError::None
				&& std::ranges::equal(Exact, Layout.GetDefaultBytes())))
	{
		return false;
	}

	alignas(FBlackboardAbi::StrideAlignment) std::array<std::byte, Stride + 3> Oversized{};
	Oversized.fill(Sentinel);
	const std::array<std::byte, Stride + 3> BeforeRebind = Oversized;
	const FBlackboardView OriginalView = Board.GetView();
	const std::span<std::byte> Unaligned = std::span{Oversized}.subspan(1);
	bHasPassed &= TestTrue(TEXT("Failed rebinding preserves an initialized board and leaves destination unchanged"),
		Board.Initialize(Layout, Unaligned.first(Stride - 1)) == EBlackboardAccessError::InsufficientStorage
			&& Oversized == BeforeRebind && Board.Write(Key, Producer, std::int32_t{9}) == EBlackboardAccessError::None
			&& Exact.front() == std::byte{9});
	if (!TestTrue(TEXT("Oversized and unaligned storage receives only the board prefix"),
			Board.Initialize(Layout, Unaligned) == EBlackboardAccessError::None
				&& std::ranges::equal(Unaligned.first(Stride), Layout.GetDefaultBytes())
				&& Oversized.front() == Sentinel && Unaligned[Stride] == Sentinel && Unaligned.back() == Sentinel))
	{
		return false;
	}

	std::int32_t Original = 0;
	std::int32_t Current = 0;
	bHasPassed &= TestTrue(TEXT("Earlier views preserve their original binding after reinitialization"),
		OriginalView.Read(Key, Original) == EBlackboardAccessError::None && Original == 9
			&& Board.GetView().Read(Key, Current) == EBlackboardAccessError::None && Current == 42);
	bHasPassed &= TestTrue(TEXT("Unaligned write and reset preserve all surrounding bytes"),
		Board.Write(Key, Producer, std::int32_t{17}) == EBlackboardAccessError::None
			&& Unaligned.front() == std::byte{17} && Board.Reset() == EBlackboardAccessError::None
			&& std::ranges::equal(Unaligned.first(Stride), Layout.GetDefaultBytes()) && Oversized.front() == Sentinel
			&& Unaligned[Stride] == Sentinel && Unaligned.back() == Sentinel);

	FBlackboardLayout EmptyLayout;
	FBlackboardBoard EmptyBoard;
	bHasPassed &= TestTrue(TEXT("Empty board initializes and resets on an empty span"),
		EmptyLayout.Prepare({}).Error == EBlackboardLayoutError::None
			&& EmptyBoard.Initialize(EmptyLayout, {}) == EBlackboardAccessError::None
			&& EmptyBoard.Reset() == EBlackboardAccessError::None);
	bHasPassed &= TestTrue(TEXT("Zero stride does not touch an oversized destination"),
		EmptyBoard.Initialize(EmptyLayout, Unaligned) == EBlackboardAccessError::None
			&& EmptyBoard.Reset() == EBlackboardAccessError::None
			&& std::ranges::equal(Unaligned.first(Stride), Layout.GetDefaultBytes()) && Unaligned[Stride] == Sentinel
			&& Unaligned.back() == Sentinel);
	return bHasPassed;
}
}

#endif
