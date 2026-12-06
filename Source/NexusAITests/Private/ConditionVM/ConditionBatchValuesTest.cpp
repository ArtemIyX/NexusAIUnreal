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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchValuesTest, "NexusAI.ConditionVM.Batch.Values",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchValuesChecks
{
public:
	template <typename T> [[nodiscard]] static bool CheckParity(EConditionBatchWorkload Workload, T Sentinel);
	[[nodiscard]] static bool CheckCapacity();

private:
	static constexpr std::size_t LaneCount = 17;
	static constexpr std::size_t FirstFailureLane = 4;
	static constexpr std::size_t LastFailureLane = LaneCount - 1;
	static constexpr std::size_t FailureCount = 2;

	template <typename T>
	[[nodiscard]] static bool CheckResults(
		const FConditionProgram& Program, const std::array<FConditionContext, LaneCount>& Contexts, T Sentinel);
	template <typename T> [[nodiscard]] static bool IsSameValue(T Left, T Right);
	[[nodiscard]] static bool IsSameFailure(
		const FConditionBatchFailure& Failure, std::size_t Lane, const FConditionEvalDiagnostic& Expected);
};

template <typename T>
bool FConditionBatchValuesChecks::CheckParity(const EConditionBatchWorkload Workload, const T Sentinel)
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(Workload, LaneCount))
	{
		return false;
	}
	std::array<FConditionContext, LaneCount> Contexts{};
	std::copy(Fixture.GetContexts().begin(), Fixture.GetContexts().end(), Contexts.begin());
	Contexts[FirstFailureLane].Agent = {};
	Contexts[LastFailureLane].Squad = {};
	return CheckResults(Fixture.GetProgram(), Contexts, Sentinel);
}

template <typename T>
bool FConditionBatchValuesChecks::CheckResults(
	const FConditionProgram& Program, const std::array<FConditionContext, LaneCount>& Contexts, const T Sentinel)
{
	std::array<T, LaneCount + 1> Values;
	Values.fill(Sentinel);
	std::array<FConditionBatchFailure, FailureCount + 1> Failures{};
	Failures.back().Lane = LaneCount;
	Failures.back().Diagnostic.Error = EConditionEvalError::DivisionByZero;
	const FConditionBatchValuesResult Result = Program.EvaluateBatchValues(Contexts, std::span{Values}, Failures);
	if (!Result.bHasValueCapacity || Result.FailureCount != FailureCount || Failures.back().Lane != LaneCount
		|| Failures.back().Diagnostic.Error != EConditionEvalError::DivisionByZero
		|| !IsSameValue(Values.back(), Sentinel))
	{
		return false;
	}

	std::size_t Failure = 0;
	for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
	{
		T Expected = Sentinel;
		const FConditionEvalDiagnostic Diagnostic = Program.Evaluate(Contexts[Lane], Expected);
		if (!IsSameValue(Values[Lane], Expected))
		{
			return false;
		}
		if (Diagnostic.Error != EConditionEvalError::None)
		{
			if (Failure >= FailureCount || !IsSameFailure(Failures[Failure], Lane, Diagnostic))
			{
				return false;
			}
			++Failure;
		}
	}
	return Failure == FailureCount && Failures.front().Lane == FirstFailureLane
		&& Failures[FailureCount - 1].Lane == LastFailureLane;
}

template <typename T> bool FConditionBatchValuesChecks::IsSameValue(const T Left, const T Right)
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

bool FConditionBatchValuesChecks::IsSameFailure(
	const FConditionBatchFailure& Failure, const std::size_t Lane, const FConditionEvalDiagnostic& Expected)
{
	const FConditionEvalDiagnostic& Actual = Failure.Diagnostic;
	return Failure.Lane == Lane && Actual.Error == Expected.Error && Actual.Offset == Expected.Offset
		&& Actual.Opcode == Expected.Opcode && Actual.BlackboardError == Expected.BlackboardError;
}

bool FConditionBatchValuesChecks::CheckCapacity()
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount))
	{
		return false;
	}
	const FConditionProgram& Program = Fixture.GetProgram();
	std::array<FConditionContext, LaneCount> Contexts{};
	std::copy(Fixture.GetContexts().begin(), Fixture.GetContexts().end(), Contexts.begin());
	Contexts[FirstFailureLane].Agent = {};
	Contexts[LastFailureLane].Squad = {};
	std::array<bool, LaneCount> Values;
	Values.fill(true);
	const std::array<bool, LaneCount> Seed = Values;
	std::array<FConditionBatchFailure, 1> Failures{{{LaneCount, {EConditionEvalError::DivisionByZero}}}};
	const FConditionBatchValuesResult Short =
		Program.EvaluateBatchValues(Contexts, std::span{Values}.first(LaneCount - 1), Failures);
	if (Short.bHasValueCapacity || Short.FailureCount != 0 || Values != Seed || Failures.front().Lane != LaneCount
		|| Failures.front().Diagnostic.Error != EConditionEvalError::DivisionByZero)
	{
		return false;
	}

	const FConditionBatchValuesResult Truncated = Program.EvaluateBatchValues(Contexts, std::span{Values}, Failures);
	bool bIsExpected = true;
	const FConditionEvalDiagnostic Expected = Program.Evaluate(Contexts[FirstFailureLane], bIsExpected);
	const std::array<bool, LaneCount> PreviousValues = Values;
	Values.fill(true);
	const FConditionBatchValuesResult Omitted = Program.EvaluateBatchValues(Contexts, std::span{Values});
	const FConditionBatchValuesResult Empty = Program.EvaluateBatchValues({}, std::span<bool>{}, Failures);
	return Truncated.bHasValueCapacity && Truncated.FailureCount == FailureCount
		&& IsSameFailure(Failures.front(), FirstFailureLane, Expected) && Omitted.bHasValueCapacity
		&& Omitted.FailureCount == FailureCount && Values == PreviousValues && Empty.bHasValueCapacity
		&& Empty.FailureCount == 0;
}

bool FConditionBatchValuesTest::RunTest(const FString&)
{
	bool bHasPassed = TestTrue(TEXT("Dense Bool results and compact failures match scalar lanes"),
		FConditionBatchValuesChecks::CheckParity(EConditionBatchWorkload::BlackboardBool, true));
	bHasPassed &= TestTrue(TEXT("Dense Float32 output preserves result bits and failed-lane sentinels"),
		FConditionBatchValuesChecks::CheckParity(EConditionBatchWorkload::BlackboardFloat, -0.0F));
	bHasPassed &= TestTrue(TEXT("Short values reject atomically and compact failures allow truncation"),
		FConditionBatchValuesChecks::CheckCapacity());
	return bHasPassed;
}
}
#endif
