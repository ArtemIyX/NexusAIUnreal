#include "ConditionBatchFixture.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchFaultsTest, "NexusAI.ConditionVM.Batch.Faults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchFaults
{
public:
	[[nodiscard]] static bool CheckInputs();
	[[nodiscard]] static bool CheckFloatFaults();
	[[nodiscard]] static bool CheckNumeric();

private:
	static constexpr std::size_t Count = 17;
	static constexpr float Sentinel = 42.0F;

	template <typename T, std::size_t Size>
	[[nodiscard]] static bool Check(
		const FConditionProgram& Program, const std::array<FConditionContext, Size>& Contexts, T Seed);

	template <typename T> [[nodiscard]] static bool IsSameValue(T Left, T Right);

	template <typename T, std::size_t Size>
	[[nodiscard]] static bool CheckLiteral(
		const std::array<std::uint8_t, Size>& Bytes, EConditionResultKind Kind, T Seed);

	static void StoreWord(std::span<std::byte> Bytes, std::size_t Offset, std::uint32_t Bits);
};

bool FConditionBatchFaults::CheckInputs()
{
	FConditionBatchFixture Fixture;
	FConditionBatchFixture Foreign;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, Count)
		|| !Foreign.Prepare(EConditionBatchWorkload::BlackboardBool, Count))
	{
		return false;
	}
	std::array<FConditionContext, Count> Inputs{};
	std::copy(Fixture.GetContexts().begin(), Fixture.GetContexts().end(), Inputs.begin());
	const Blackboard::FBlackboardSize Stride = Fixture.GetProgram().GetLayoutBindings().Agent->GetStride();
	constexpr std::size_t EnabledOffset = 12;
	std::byte& Enabled = Fixture.GetMutableAgentBytes()[1 + 4 * Stride + EnabledOffset];
	const std::byte Original = Enabled;
	Enabled = std::byte{2};
	const bool bHasMalformedParity = Check(Fixture.GetProgram(), Inputs, true);
	Enabled = Original;
	Inputs.front().Agent = {};
	Inputs[8].Squad = Foreign.GetContexts()[8].Squad;
	Inputs.back().Agent = {};
	return bHasMalformedParity && Check(Fixture.GetProgram(), Inputs, true)
		&& Check(Fixture.GetProgram(), Inputs, Sentinel);
}

bool FConditionBatchFaults::CheckFloatFaults()
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardFloat, Count))
	{
		return false;
	}
	std::array<FConditionContext, Count> Inputs{};
	std::copy(Fixture.GetContexts().begin(), Fixture.GetContexts().end(), Inputs.begin());
	const FConditionLayoutBindings Layouts = Fixture.GetProgram().GetLayoutBindings();
	constexpr std::size_t HealthOffset = 8;
	constexpr std::size_t FactorOffset = 4;
	constexpr std::uint32_t NaNBits = 0x7FC00000U;
	constexpr std::uint32_t NegativeZeroBits = 0x80000000U;
	constexpr std::uint32_t PositiveSubnormalBits = 1U;
	StoreWord(Fixture.GetMutableAgentBytes(), 1 + HealthOffset, NaNBits);
	const bool bHasNonFiniteParity = Check(Fixture.GetProgram(), Inputs, Sentinel);
	StoreWord(Fixture.GetMutableAgentBytes(), 1 + HealthOffset, 0);
	StoreWord(Fixture.GetMutableSquadBytes(), 1 + 7 * Layouts.Squad->GetStride() + FactorOffset, NegativeZeroBits);
	StoreWord(Fixture.GetMutableAgentBytes(), 1 + 8 * Layouts.Agent->GetStride() + HealthOffset, PositiveSubnormalBits);
	return bHasNonFiniteParity && Check(Fixture.GetProgram(), Inputs, Sentinel);
}

bool FConditionBatchFaults::CheckNumeric()
{
	constexpr std::array<std::uint8_t, 12> MinSignZero{0x03, 0, 0, 0, 0x80, 0x03, 0, 0, 0, 0, 0x2C, 0x7F};
	constexpr std::array<std::uint8_t, 12> MaxSignZero{0x03, 0, 0, 0, 0, 0x03, 0, 0, 0, 0x80, 0x2D, 0x7F};
	constexpr std::array<std::uint8_t, 12> Overflow{0x03, 0xFF, 0xFF, 0x7F, 0x7F, 0x03, 0, 0, 0, 0x40, 0x2A, 0x7F};
	constexpr std::array<std::uint8_t, 12> GradualUnderflow{0x03, 1, 0, 0, 0, 0x03, 2, 0, 0, 0, 0x28, 0x7F};
	constexpr std::array<std::uint8_t, 12> ExactInt32{0x02, 0, 0, 0, 1, 0x02, 1, 0, 0, 1, 0x20, 0x7F};
	return CheckLiteral(MinSignZero, EConditionResultKind::Float32, Sentinel)
		&& CheckLiteral(MaxSignZero, EConditionResultKind::Float32, Sentinel)
		&& CheckLiteral(Overflow, EConditionResultKind::Float32, Sentinel)
		&& CheckLiteral(GradualUnderflow, EConditionResultKind::Float32, Sentinel)
		&& CheckLiteral(ExactInt32, EConditionResultKind::Bool, false);
}

template <typename T, std::size_t Size>
bool FConditionBatchFaults::CheckLiteral(
	const std::array<std::uint8_t, Size>& Bytes, const EConditionResultKind Kind, const T Seed)
{
	FConditionProgram Program;
	const FConditionProgramDefinition Definition{FConditionAbi::Version, Kind, std::as_bytes(std::span{Bytes})};
	const std::array<FConditionContext, Count> Inputs{};
	return Program.Prepare(Definition).Error == EConditionPrepareError::None && Check(Program, Inputs, Seed);
}

template <typename T, std::size_t Size>
bool FConditionBatchFaults::Check(
	const FConditionProgram& Program, const std::array<FConditionContext, Size>& Contexts, const T Seed)
{
	std::array<FConditionBatchLane<T>, Size> Results{};
	for (FConditionBatchLane<T>& Lane : Results)
	{
		Lane.Value = Seed;
	}
	if (!Program.EvaluateBatch(Contexts, std::span{Results}))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Size; ++Index)
	{
		T Scalar = Seed;
		const FConditionEvalDiagnostic Expected = Program.Evaluate(Contexts[Index], Scalar);
		const FConditionEvalDiagnostic Actual = Results[Index].Diagnostic;
		if (Expected.Error != Actual.Error || Expected.Offset != Actual.Offset || Expected.Opcode != Actual.Opcode
			|| Expected.BlackboardError != Actual.BlackboardError || !IsSameValue(Scalar, Results[Index].Value))
		{
			return false;
		}
	}
	return true;
}

template <typename T> bool FConditionBatchFaults::IsSameValue(const T Left, const T Right)
{
	if constexpr (std::is_same_v<T, float>)
	{
		return std::bit_cast<std::uint32_t>(Left) == std::bit_cast<std::uint32_t>(Right);
	}
	else
	{
		return Left == Right;
	}
}

void FConditionBatchFaults::StoreWord(
	const std::span<std::byte> Bytes, const std::size_t Offset, const std::uint32_t Bits)
{
	for (std::size_t Byte = 0; Byte < sizeof(Bits); ++Byte)
	{
		Bytes[Offset + Byte] = static_cast<std::byte>((Bits >> (Byte * 8)) & 0xFFU);
	}
}

bool FConditionBatchFaultsTest::RunTest(const FString&)
{
	bool bHasPassed = TestTrue(TEXT("Missing, foreign and malformed lanes preserve scalar failure ordering"),
		FConditionBatchFaults::CheckInputs());
	bHasPassed &= TestTrue(TEXT("NaN, negative-zero division and subnormal input match scalar lanes"),
		FConditionBatchFaults::CheckFloatFaults());
	bHasPassed &= TestTrue(TEXT("Signed-zero ties, overflow and exact Int32 comparisons match scalar"),
		FConditionBatchFaults::CheckNumeric());
	return bHasPassed;
}
}
#endif
