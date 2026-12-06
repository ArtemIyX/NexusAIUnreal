#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardFloatAccessTest, "NexusAI.Blackboard.Access.Float",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardFloatAccessTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Producer = 1;
	using FLimits = std::numeric_limits<float>;
	constexpr std::array<FBlackboardKeyDefinition, 1> Schema{{
		{"Scalar", EBlackboardValueType::Float32, -0.0F, Producer},
	}};
	FBlackboardLayout Layout;
	TBlackboardKey<float> Scalar;
	FBlackboardBoard Board;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Storage{};
	if (!TestTrue(TEXT("Initialize finite float board"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Layout.Resolve("Scalar", Scalar) == EBlackboardAccessError::None
				&& Board.Initialize(Layout, Storage) == EBlackboardAccessError::None))
	{
		return false;
	}
	constexpr std::array<std::byte, 4> SignedZeroBytes{std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0x80}};
	bool bHasPassed = TestTrue(TEXT("Negative zero default preserves its encoded sign bit"),
		std::equal(SignedZeroBytes.begin(), SignedZeroBytes.end(), Storage.begin()));

	const FBlackboardView View = Board.GetView();
	constexpr std::array<float, 6> Finite{
		FLimits::lowest(), FLimits::max(), FLimits::min(), FLimits::denorm_min(), -0.0F, 0.0F};
	for (const float Input : Finite)
	{
		float Output = 1.0F;
		bHasPassed &= TestTrue(TEXT("Finite float round trip preserves all representation bits"),
			Board.Write(Scalar, Producer, Input) == EBlackboardAccessError::None
				&& View.Read(Scalar, Output) == EBlackboardAccessError::None
				&& std::bit_cast<std::uint32_t>(Input) == std::bit_cast<std::uint32_t>(Output));
	}

	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Saved = Storage;
	constexpr std::array<float, 3> Nonfinite{FLimits::infinity(), -FLimits::infinity(), FLimits::quiet_NaN()};
	for (const float Input : Nonfinite)
	{
		bHasPassed &= TestTrue(TEXT("Nonfinite writes leave the board byte-for-byte unchanged"),
			Board.Write(Scalar, Producer, Input) == EBlackboardAccessError::InvalidValue && Storage == Saved);
	}

	constexpr std::array<std::byte, 4> InfinityBytes{std::byte{0}, std::byte{0}, std::byte{0x80}, std::byte{0x7F}};
	std::copy(InfinityBytes.begin(), InfinityBytes.end(), Storage.begin());
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Malformed = Storage;
	float Output = -3.0F;
	bHasPassed &= TestTrue(TEXT("Injected nonfinite storage cannot pass a checked read"),
		View.Read(Scalar, Output) == EBlackboardAccessError::InvalidValue && Output == -3.0F && Storage == Malformed);
	return bHasPassed;
}
}

#endif
