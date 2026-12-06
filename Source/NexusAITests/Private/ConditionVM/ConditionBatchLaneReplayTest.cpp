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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchLaneReplayTest, "NexusAI.ConditionVM.Batch.LaneReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchLaneReplay
{
public:
	static void WriteFloatBits(std::span<std::byte> Bytes, std::size_t Offset, std::uint32_t Bits);
};

void FConditionBatchLaneReplay::WriteFloatBits(
	const std::span<std::byte> Bytes, const std::size_t Offset, const std::uint32_t Bits)
{
	for (std::size_t Byte = 0; Byte < sizeof(Bits); ++Byte)
	{
		Bytes[Offset + Byte] = static_cast<std::byte>((Bits >> (Byte * 8)) & 0xFFU);
	}
}

bool FConditionBatchLaneReplayTest::RunTest(const FString&)
{
	constexpr std::size_t Width = 8;
	constexpr std::size_t Count = Width * 2 + 1;
	constexpr float Sentinel = 42.0F;
	constexpr std::size_t HealthOffset = 8;
	constexpr std::size_t FactorOffset = 4;
	constexpr std::size_t FixtureBoardPrefix = 1;
	constexpr std::uint32_t NaNBits = 0x7FC00000U;
	constexpr std::uint32_t NegativeZeroBits = 0x80000000U;
	constexpr std::uint32_t LargestFiniteBits = 0x7F7FFFFFU;
	constexpr std::array<std::uint8_t, 14> Code{
		0x12, HealthOffset, 0, 0x03, 0, 0, 0x80, 0x40, 0x2A, 0x15, FactorOffset, 0, 0x2B, 0x7F};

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
	if (!TestTrue(TEXT("Prepare the lane replay program"),
			Program.Prepare(Definition, Layouts).Error == EConditionPrepareError::None))
	{
		return false;
	}

	const std::size_t AgentStride = Layouts.Agent->GetStride();
	const std::size_t SquadStride = Layouts.Squad->GetStride();
	FConditionBatchLaneReplay::WriteFloatBits(
		Fixture.GetMutableAgentBytes(), FixtureBoardPrefix + AgentStride + HealthOffset, NaNBits);
	FConditionBatchLaneReplay::WriteFloatBits(
		Fixture.GetMutableSquadBytes(), FixtureBoardPrefix + 2 * SquadStride + FactorOffset, NegativeZeroBits);
	FConditionBatchLaneReplay::WriteFloatBits(
		Fixture.GetMutableAgentBytes(), FixtureBoardPrefix + 3 * AgentStride + HealthOffset, LargestFiniteBits);
	std::array<FConditionContext, Count> Inputs;
	std::ranges::copy(Fixture.GetContexts(), Inputs.begin());
	Inputs.front().Agent = {};
	for (std::size_t Index = Width; Index < Width * 2; ++Index)
	{
		Inputs[Index].Squad = {};
	}

	std::array<FConditionBatchLane<float>, Count> Results{};
	for (FConditionBatchLane<float>& Result : Results)
	{
		Result.Value = Sentinel;
	}
	if (!TestTrue(TEXT("Evaluate a partially failing packet, a fully failing packet, and a valid tail"),
			Program.EvaluateBatch(Inputs, Results)))
	{
		return false;
	}
	bool bHasPassed = true;
	constexpr std::size_t PartialPacketFailures = 4;
	for (std::size_t Lane = 0; Lane < Count; ++Lane)
	{
		float Scalar = Sentinel;
		const FConditionEvalDiagnostic Expected = Program.Evaluate(Inputs[Lane], Scalar);
		const FConditionEvalDiagnostic Actual = Results[Lane].Diagnostic;
		const bool bIsFailure = Lane < PartialPacketFailures || (Lane >= Width && Lane < Width * 2);
		bHasPassed &= TestTrue(TEXT("Match full scalar diagnostics and preserve values for failed lanes"),
			bIsFailure == (Expected.Error != EConditionEvalError::None) && Expected.Error == Actual.Error
				&& Expected.Offset == Actual.Offset && Expected.Opcode == Actual.Opcode
				&& Expected.BlackboardError == Actual.BlackboardError
				&& std::bit_cast<std::uint32_t>(Results[Lane].Value) == std::bit_cast<std::uint32_t>(Scalar));
	}
	return bHasPassed;
}
}
#endif
