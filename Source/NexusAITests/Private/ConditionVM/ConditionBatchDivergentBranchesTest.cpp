#include "ConditionBatchFixture.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchDivergentBranchesTest, "NexusAI.ConditionVM.Batch.DivergentBranches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchDivergentBranches
{
public:
	[[nodiscard]] static bool CheckLane(const FConditionProgram& Program, const FConditionContext& Input,
		const FConditionBatchLane<float>& Result, bool bIsFailure);
	static void WriteFloatBits(std::span<std::byte> Bytes, std::size_t Offset, std::uint32_t Bits);
	static constexpr float Sentinel = 42.0F;
};

void FConditionBatchDivergentBranches::WriteFloatBits(
	const std::span<std::byte> Bytes, const std::size_t Offset, const std::uint32_t Bits)
{
	for (std::size_t Byte = 0; Byte < sizeof(Bits); ++Byte)
	{
		Bytes[Offset + Byte] = static_cast<std::byte>((Bits >> (Byte * 8)) & 0xFFU);
	}
}

bool FConditionBatchDivergentBranches::CheckLane(const FConditionProgram& Program, const FConditionContext& Input,
	const FConditionBatchLane<float>& Result, const bool bIsFailure)
{
	float Scalar = Sentinel;
	const FConditionEvalDiagnostic Expected = Program.Evaluate(Input, Scalar);
	const FConditionEvalDiagnostic Actual = Result.Diagnostic;
	return bIsFailure == (Expected.Error != EConditionEvalError::None) && Expected.Error == Actual.Error
		&& Expected.Offset == Actual.Offset && Expected.Opcode == Actual.Opcode
		&& Expected.BlackboardError == Actual.BlackboardError
		&& std::bit_cast<std::uint32_t>(Result.Value) == std::bit_cast<std::uint32_t>(Scalar);
}

bool FConditionBatchDivergentBranchesTest::RunTest(const FString&)
{
	using FParity = FConditionBatchDivergentBranches;
	constexpr std::size_t Count = 17;
	constexpr std::size_t HealthOffset = 8;
	constexpr std::size_t FactorOffset = 4;
	constexpr std::size_t FixtureBoardPrefix = 1;
	constexpr std::uint32_t NaNBits = 0x7FC00000U;
	constexpr std::uint32_t NegativeZeroBits = 0x80000000U;
	constexpr FConditionEventMask FirstEvent = 1;
	constexpr FConditionEventMask SecondEvent = 2;

	// Keep 4.0 live across both branches. Join with Health / Factor, -0.0, or 2.0, then add.
	constexpr std::array<std::uint8_t, 46> Code{0x03, 0, 0, 0x80, 0x40, 0x33, FirstEvent, 0, 0, 0, 0x42, 10, 0, 0x12,
		HealthOffset, 0, 0x15, FactorOffset, 0, 0x2B, 0x40, 21, 0, 0x33, SecondEvent, 0, 0, 0, 0x41, 8, 0, 0x03, 0, 0,
		0, 0x80, 0x40, 5, 0, 0x03, 0, 0, 0, 0x40, 0x28, 0x7F};
	FConditionBatchFixture Fixture;
	if (!TestTrue(
			TEXT("Prepare the float board fixture"), Fixture.Prepare(EConditionBatchWorkload::BlackboardFloat, Count)))
	{
		return false;
	}
	FConditionProgram Program;
	const FConditionLayoutBindings Layouts = Fixture.GetProgram().GetLayoutBindings();
	const FConditionProgramDefinition Definition{FConditionAbi::Version, EConditionResultKind::Float32,
		std::as_bytes(std::span{Code}), Layouts.Agent->GetHash(), Layouts.Squad->GetHash()};
	if (!TestTrue(TEXT("Prepare nested forward branches with a live value at the merge"),
			Program.Prepare(Definition, Layouts).Error == EConditionPrepareError::None))
	{
		return false;
	}

	const std::size_t AgentStride = Layouts.Agent->GetStride();
	const std::size_t SquadStride = Layouts.Squad->GetStride();
	FParity::WriteFloatBits(Fixture.GetMutableAgentBytes(), FixtureBoardPrefix + HealthOffset, NaNBits);
	FParity::WriteFloatBits(Fixture.GetMutableAgentBytes(), FixtureBoardPrefix + AgentStride + HealthOffset, NaNBits);
	FParity::WriteFloatBits(
		Fixture.GetMutableSquadBytes(), FixtureBoardPrefix + 2 * SquadStride + FactorOffset, NegativeZeroBits);
	FParity::WriteFloatBits(
		Fixture.GetMutableSquadBytes(), FixtureBoardPrefix + 3 * SquadStride + FactorOffset, NegativeZeroBits);

	std::array<FConditionContext, Count> Inputs;
	std::ranges::copy(Fixture.GetContexts(), Inputs.begin());
	for (std::size_t Lane = 0; Lane < Count; ++Lane)
	{
		Inputs[Lane].PendingEvents = Lane % 2 == 0 ? FirstEvent : 0;
		Inputs[Lane].PendingEvents |= Lane % 3 == 0 ? SecondEvent : 0;
	}
	std::array<FConditionBatchLane<float>, Count> Results{};
	for (FConditionBatchLane<float>& Result : Results)
	{
		Result.Value = FParity::Sentinel;
	}
	if (!TestTrue(TEXT("Evaluate mixed paths and a scalar tail"), Program.EvaluateBatch(Inputs, Results)))
	{
		return false;
	}

	bool bHasPassed = true;
	for (std::size_t Lane = 0; Lane < Count; ++Lane)
	{
		const bool bIsFailure = Lane == 1 || Lane == 3;
		bHasPassed &= TestTrue(TEXT("Match joins, skipped Blackboard faults, and selected lane diagnostics"),
			FParity::CheckLane(Program, Inputs[Lane], Results[Lane], bIsFailure));
	}
	return bHasPassed;
}
}
#endif
