#include "ConditionBatchFixture.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>
#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchWideTest, "NexusAI.ConditionVM.Batch.Wide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchWideChecks
{
public:
	static constexpr std::size_t WideWidth = 16;
	static constexpr std::size_t MaxCount = WideWidth * 2 + 1;

	template <typename T>
	[[nodiscard]] static bool Check(
		const FConditionProgram& Program, const std::span<const FConditionContext> Contexts, const T Seed)
	{
		std::array<FConditionBatchLane<T>, MaxCount + 1> Lanes;
		for (FConditionBatchLane<T>& Lane : Lanes)
		{
			Lane = {Seed, {EConditionEvalError::DivisionByZero, FConditionAbi::InvalidByteOffset}};
		}
		if (!Program.EvaluateBatch(Contexts, std::span{Lanes}))
		{
			return false;
		}
		for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
		{
			T Scalar = Seed;
			const FConditionEvalDiagnostic Expected = Program.Evaluate(Contexts[Lane], Scalar);
			const FConditionEvalDiagnostic& Actual = Lanes[Lane].Diagnostic;
			if (Expected.Error != Actual.Error || Expected.Offset != Actual.Offset || Expected.Opcode != Actual.Opcode
				|| Expected.BlackboardError != Actual.BlackboardError || !IsSame(Scalar, Lanes[Lane].Value))
			{
				return false;
			}
		}
		return Lanes[Contexts.size()].Diagnostic.Error == EConditionEvalError::DivisionByZero
			&& IsSame(Seed, Lanes[Contexts.size()].Value);
	}

private:
	template <typename T> [[nodiscard]] static bool IsSame(const T Left, const T Right)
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
};

bool FConditionBatchWideTest::RunTest(const FString&)
{
	using FChecks = FConditionBatchWideChecks;
	FConditionBatchFixture BoardBool;
	FConditionBatchFixture BoardFloat;
	FConditionBatchFixture Branch;
	if (!BoardBool.Prepare(EConditionBatchWorkload::BlackboardBool, FChecks::MaxCount)
		|| !BoardFloat.Prepare(EConditionBatchWorkload::BlackboardFloat, FChecks::MaxCount)
		|| !Branch.Prepare(EConditionBatchWorkload::ShortCircuit, FChecks::MaxCount))
	{
		AddError(TEXT("Unable to prepare width regression fixtures"));
		return false;
	}

	constexpr float Sentinel = -0.0F;
	TestTrue(TEXT("Bool lanes preserve order across the 16-lane boundary"),
		FChecks::Check(BoardBool.GetProgram(), BoardBool.GetContexts().first(FChecks::WideWidth - 1), true)
			&& FChecks::Check(BoardBool.GetProgram(), BoardBool.GetContexts().first(FChecks::WideWidth), true)
			&& FChecks::Check(BoardBool.GetProgram(), BoardBool.GetContexts(), true));
	TestTrue(TEXT("Float lanes match scalar bits across two 16-lane groups and a scalar tail"),
		FChecks::Check(BoardFloat.GetProgram(), BoardFloat.GetContexts(), Sentinel));
	TestTrue(TEXT("Branching program matches scalar at the wide width"),
		FChecks::Check(Branch.GetProgram(), Branch.GetContexts(), true));

	std::array<FConditionContext, FChecks::MaxCount> ModifiedViews;
	std::copy(BoardFloat.GetContexts().begin(), BoardFloat.GetContexts().end(), ModifiedViews.begin());
	for (FConditionContext& Context : ModifiedViews)
	{
		Context.Squad = ModifiedViews.front().Squad;
	}
	TestTrue(TEXT("Shared squad data is broadcast without changing per-agent results"),
		FChecks::Check(BoardFloat.GetProgram(), ModifiedViews, Sentinel));
	ModifiedViews[FChecks::WideWidth - 1].Agent = {};
	TestTrue(TEXT("A fault in the upper half preserves diagnostic offset and seeded value"),
		FChecks::Check(BoardFloat.GetProgram(), ModifiedViews, Sentinel));

	constexpr std::array<std::uint8_t, 12> MinSignZero{0x03, 0, 0, 0, 0x80, 0x03, 0, 0, 0, 0, 0x2C, 0x7F};
	FConditionProgram MinProgram;
	const FConditionProgramDefinition Definition{
		FConditionAbi::Version, EConditionResultKind::Float32, std::as_bytes(std::span{MinSignZero})};
	if (!TestTrue(TEXT("Prepare signed-zero min expression"),
			MinProgram.Prepare(Definition).Error == EConditionPrepareError::None))
	{
		return false;
	}
	TestTrue(TEXT("A min tie keeps the left operand's signed zero"),
		FChecks::Check(MinProgram, std::array<FConditionContext, FChecks::WideWidth>{}, 1.0F));
	return true;
}
}
#endif
