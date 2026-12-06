#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "Blackboard/Data/Structs/BlackboardInt32Batch.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardBatchReadTest, "NexusAI.Blackboard.Batch.Int32",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardBatchReadTest::RunTest(const FString&)
{
	using EError = EBlackboardAccessError;
	constexpr std::size_t BoardCount = 25;
	constexpr std::size_t Stride = 16;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::int32_t Sentinel = 42;
	constexpr std::array<FBlackboardKeyDefinition, 2> Keys{{
		{"A", EBlackboardValueType::Int32, std::int32_t{0}, Producer},
		{"Score", EBlackboardValueType::Int32, std::int32_t{0}, Producer},
	}};
	FBlackboardLayout Layout;
	FBlackboardLayout Foreign;
	TBlackboardKey<std::int32_t> Key;
	if (!TestTrue(TEXT("Prepare identical layouts and resolve Score"),
			Layout.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
				&& Foreign.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
				&& Layout.Resolve("Score", Key) == EError::None && Layout.GetStride() == Stride))
	{
		return false;
	}

	std::array<std::byte, BoardCount * Stride + 1> Backing{};
	const std::span<std::byte> Pool = std::span{Backing}.subspan(1);
	std::array<std::int32_t, BoardCount> Expected{};
	for (std::size_t Index = 0; Index < BoardCount; ++Index)
	{
		Expected[Index] = std::numeric_limits<std::int32_t>::min() + static_cast<std::int32_t>(Index);
		FBlackboardBoard Board;
		if (Board.Initialize(Layout, Pool.subspan(Index * Stride, Stride)) != EError::None
			|| Board.Write(Key, Producer, Expected[Index]) != EError::None)
		{
			AddError(TEXT("Pool initialization failed"));
			return false;
		}
	}

	const std::array<std::byte, Backing.size()> Before = Backing;
	std::array<std::int32_t, BoardCount> Output{};
	std::array<std::int32_t, BoardCount> Unchanged{};
	Unchanged.fill(Sentinel);
	bool bHasPassed = TestTrue(TEXT("Read two or more vectors and a tail from an unaligned pool"),
		FBlackboardView::ReadInt32Batch(Layout, {Key, Pool, Output}) == EError::None && Output == Expected);
	Output = Unchanged;
	bHasPassed &= TestTrue(TEXT("Read a single board and preserve the rest of the output"),
		FBlackboardView::ReadInt32Batch(Layout, {Key, Pool.first(Stride), std::span{Output}.first(1)}) == EError::None
			&& Output.front() == Expected.front()
			&& std::equal(Output.begin() + 1, Output.end(), Unchanged.begin() + 1));
	Output = Unchanged;
	bHasPassed &= TestTrue(TEXT("Reject a short pool and foreign or invalid handle without touching output"),
		FBlackboardView::ReadInt32Batch(Layout, {Key, Pool.first(Pool.size() - 1), Output})
				== EError::InsufficientStorage
			&& FBlackboardView::ReadInt32Batch(Layout, {Key, Pool.first(Stride - 1), std::span{Output}.first(1)})
				   == EError::InsufficientStorage
			&& FBlackboardView::ReadInt32Batch(Foreign, {Key, Pool, Output}) == EError::LayoutMismatch
			&& FBlackboardView::ReadInt32Batch(Layout, {{}, Pool, Output}) == EError::InvalidKey
			&& Output == Unchanged);
	bHasPassed &= TestTrue(TEXT("An empty output needs no backing storage"),
		FBlackboardView::ReadInt32Batch(Layout, {Key, {}, {}}) == EError::None);
	bHasPassed &= TestTrue(TEXT("Reject an overlapping output"),
		FBlackboardView::ReadInt32Batch(Layout, {Key, std::as_bytes(std::span{Output}), std::span{Output}.first(1)})
				== EError::OverlappingStorage
			&& Output == Unchanged && Backing == Before);
	return bHasPassed;
}
}
#endif
