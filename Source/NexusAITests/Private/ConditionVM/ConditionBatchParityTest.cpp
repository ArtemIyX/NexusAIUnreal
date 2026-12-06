#include "ConditionBatchFixture.h"
#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchParityTest, "NexusAI.ConditionVM.Batch.Parity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchParity
{
public:
	template <typename T> [[nodiscard]] static bool Check(EConditionBatchWorkload Workload);
	[[nodiscard]] static bool CheckLiteralAndEventResults();

private:
	template <typename T>
	[[nodiscard]] static bool CheckCount(const FConditionBatchFixture& Fixture, std::size_t Count);

	template <typename T>
	[[nodiscard]] static bool CheckLane(
		const FConditionProgram& Program, const FConditionContext& Context, const FConditionBatchLane<T>& Result);

	template <typename T> [[nodiscard]] static bool IsSame(T Left, T Right);

	static constexpr std::array<std::size_t, 7> Counts{0, 1, 7, 8, 9, 64, 65};
};

template <typename T> bool FConditionBatchParity::Check(const EConditionBatchWorkload Workload)
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(Workload, Counts.back()))
	{
		return false;
	}
	const std::vector<std::byte> AgentBefore(Fixture.GetAgentBytes().begin(), Fixture.GetAgentBytes().end());
	const std::vector<std::byte> SquadBefore(Fixture.GetSquadBytes().begin(), Fixture.GetSquadBytes().end());
	for (const std::size_t Count : Counts)
	{
		if (!CheckCount<T>(Fixture, Count))
		{
			return false;
		}
	}
	return std::equal(AgentBefore.begin(), AgentBefore.end(), Fixture.GetAgentBytes().begin())
		&& std::equal(SquadBefore.begin(), SquadBefore.end(), Fixture.GetSquadBytes().begin());
}

template <typename T>
bool FConditionBatchParity::CheckCount(const FConditionBatchFixture& Fixture, const std::size_t Count)
{
	const FConditionProgram& Program = Fixture.GetProgram();
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts().first(Count);
	std::vector<FConditionBatchLane<T>> Lanes(Count + 1);
	Lanes.back().Diagnostic.Error = EConditionEvalError::DivisionByZero;
	if (!Program.EvaluateBatch(Contexts, std::span{Lanes})
		|| Lanes.back().Diagnostic.Error != EConditionEvalError::DivisionByZero)
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Count; ++Index)
	{
		if (!CheckLane(Program, Contexts[Index], Lanes[Index]))
		{
			return false;
		}
	}
	if (Count == 0)
	{
		return true;
	}
	const EConditionEvalError Before = Lanes.front().Diagnostic.Error;
	const bool bIsAccepted = Program.EvaluateBatch(Contexts, std::span{Lanes}.first(Count - 1));
	return !bIsAccepted && Lanes.front().Diagnostic.Error == Before;
}

template <typename T>
bool FConditionBatchParity::CheckLane(
	const FConditionProgram& Program, const FConditionContext& Context, const FConditionBatchLane<T>& Result)
{
	T Scalar{};
	const FConditionEvalDiagnostic Expected = Program.Evaluate(Context, Scalar);
	return Expected.Error == EConditionEvalError::None && Result.Diagnostic.Error == Expected.Error
		&& IsSame(Scalar, Result.Value);
}

template <typename T> bool FConditionBatchParity::IsSame(const T Left, const T Right)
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

bool FConditionBatchParity::CheckLiteralAndEventResults()
{
	using EOp = EConditionOpcode;
	constexpr std::array<std::uint8_t, 3> LiteralFalse{
		static_cast<std::uint8_t>(EOp::PushBool), 0, static_cast<std::uint8_t>(EOp::Return)};
	constexpr std::array<std::uint8_t, 6> Event{
		static_cast<std::uint8_t>(EOp::EventSet), 1, 0, 0, 0, static_cast<std::uint8_t>(EOp::Return)};
	constexpr std::size_t LaneCount = 8;
	FConditionProgram LiteralProgram;
	FConditionProgram EventProgram;
	if (LiteralProgram
				.Prepare({FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{LiteralFalse})})
				.Error
			!= EConditionPrepareError::None
		|| EventProgram.Prepare({FConditionAbi::Version, EConditionResultKind::Bool, std::as_bytes(std::span{Event})})
				   .Error
			   != EConditionPrepareError::None)
	{
		return false;
	}
	std::array<FConditionContext, LaneCount> Contexts{};
	std::array<FConditionBatchLane<bool>, LaneCount> LiteralLanes{};
	std::array<bool, LaneCount> EventValues{};
	for (std::size_t Lane = 0; Lane < LaneCount; ++Lane)
	{
		Contexts[Lane].PendingEvents = static_cast<std::uint32_t>(Lane % 2);
		LiteralLanes[Lane] = {true, {EConditionEvalError::DivisionByZero}};
	}
	const FConditionBatchValuesResult EventResult = EventProgram.EvaluateBatchValues(Contexts, EventValues);
	if (!LiteralProgram.EvaluateBatch(Contexts, LiteralLanes) || !EventResult.bHasValueCapacity
		|| EventResult.FailureCount != 0)
	{
		return false;
	}
	for (std::size_t Lane = 0; Lane < LaneCount; ++Lane)
	{
		if (LiteralLanes[Lane].Value || LiteralLanes[Lane].Diagnostic.Error != EConditionEvalError::None
			|| EventValues[Lane] != (Contexts[Lane].PendingEvents != 0))
		{
			return false;
		}
	}
	return true;
}

bool FConditionBatchParityTest::RunTest(const FString&)
{
	bool bHasPassed = TestTrue(TEXT("False literals clear lane diagnostics and event results remain lane-dependent"),
		FConditionBatchParity::CheckLiteralAndEventResults());
	bHasPassed &= TestTrue(TEXT("Bool literals agree with scalar including packet tails"),
		FConditionBatchParity::Check<bool>(EConditionBatchWorkload::LiteralBool));
	bHasPassed &= TestTrue(TEXT("Agent and Squad Bool and Int32/Float comparisons agree with scalar"),
		FConditionBatchParity::Check<bool>(EConditionBatchWorkload::BlackboardBool));
	bHasPassed &= TestTrue(TEXT("Float32 arithmetic agrees bitwise with scalar"),
		FConditionBatchParity::Check<float>(EConditionBatchWorkload::BlackboardFloat));
	bHasPassed &= TestTrue(TEXT("Programs with divergent forward branches match scalar results"),
		FConditionBatchParity::Check<bool>(EConditionBatchWorkload::ShortCircuit));
	return bHasPassed;
}
}
#endif
