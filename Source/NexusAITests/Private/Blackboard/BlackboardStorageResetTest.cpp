#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardStorageResetTest, "NexusAI.Blackboard.Storage.Reset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardStorageResetTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::size_t Stride = FBlackboardAbi::StrideAlignment;
	constexpr std::array<FBlackboardKeyDefinition, 1> Schema{{
		{"Active", EBlackboardValueType::Bool, false, Producer},
	}};
	FBlackboardLayout Layout;
	TBlackboardKey<bool> Active;
	if (!TestTrue(TEXT("Prepare a shared layout"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Layout.Resolve("Active", Active) == EBlackboardAccessError::None))
	{
		return false;
	}

	FBlackboardBoard First;
	FBlackboardBoard Second;
	std::array<std::byte, Stride * 2> Pool{};
	const std::span<std::byte> FirstBytes = std::span{Pool}.first(Stride);
	const std::span<std::byte> SecondBytes = std::span{Pool}.subspan(Stride);
	if (!TestTrue(TEXT("Initialize adjacent boards at the prepared stride"),
			First.Initialize(Layout, FirstBytes) == EBlackboardAccessError::None
				&& Second.Initialize(Layout, SecondBytes) == EBlackboardAccessError::None))
	{
		return false;
	}
	const FBlackboardView FirstView = First.GetView();
	const FBlackboardView SecondView = Second.GetView();
	bool bIsFirstActive = false;
	bool bIsSecondActive = true;
	bool bHasPassed = TestTrue(TEXT("Publishing to the first board leaves the second at its default"),
		First.Write(Active, Producer, true) == EBlackboardAccessError::None
			&& FirstView.Read(Active, bIsFirstActive) == EBlackboardAccessError::None && bIsFirstActive
			&& SecondView.Read(Active, bIsSecondActive) == EBlackboardAccessError::None && !bIsSecondActive);

	FirstBytes.back() = std::byte{0xFF};
	bHasPassed &= TestTrue(TEXT("Reset restores key bytes and stride padding of only the selected board"),
		Second.Write(Active, Producer, true) == EBlackboardAccessError::None
			&& First.Reset() == EBlackboardAccessError::None && std::ranges::equal(FirstBytes, Layout.GetDefaultBytes())
			&& FirstView.Read(Active, bIsFirstActive) == EBlackboardAccessError::None && !bIsFirstActive
			&& SecondView.Read(Active, bIsSecondActive) == EBlackboardAccessError::None && bIsSecondActive);
	return bHasPassed;
}
}

#endif
