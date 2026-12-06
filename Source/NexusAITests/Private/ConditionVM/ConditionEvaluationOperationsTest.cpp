#include "ConditionTestBytecode.h"
#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <limits>
#include <utility>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionEvaluationOperationsTest, "NexusAI.ConditionVM.Evaluation.Operations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionEvaluationOperationsTest::RunTest(const FString&)
{
	using EOp = EConditionOpcode;
	using FComparison = std::pair<EOp, bool>;
	constexpr std::array<FComparison, 6> Comparisons{{
		{EOp::CompareLess, true},
		{EOp::CompareLessEqual, true},
		{EOp::CompareGreater, false},
		{EOp::CompareGreaterEqual, false},
		{EOp::CompareEqual, false},
		{EOp::CompareNotEqual, true},
	}};
	bool bHasPassed = true;
	for (const FComparison& Comparison : Comparisons)
	{
		FConditionTestBytecode IntBytes;
		IntBytes.Push(std::numeric_limits<std::int32_t>::min());
		IntBytes.Push(std::numeric_limits<std::int32_t>::max());
		IntBytes.Append(Comparison.first);
		IntBytes.Append(EOp::Return);
		FConditionProgram Ints;
		bool bIsResult = !Comparison.second;
		bHasPassed &= TestTrue(TEXT("Int32 comparisons handle extremes without subtraction overflow"),
			Ints.Prepare({1, EConditionResultKind::Bool, IntBytes.GetBytes()}).Error == EConditionPrepareError::None
				&& Ints.Evaluate({}, bIsResult).Error == EConditionEvalError::None && bIsResult == Comparison.second);

		FConditionTestBytecode FloatBytes;
		FloatBytes.Push(-2.0F);
		FloatBytes.Push(3.0F);
		FloatBytes.Append(Comparison.first);
		FloatBytes.Append(EOp::Return);
		FConditionProgram Floats;
		bIsResult = !Comparison.second;
		bHasPassed &= TestTrue(TEXT("Float32 comparisons obey left-right operand order"),
			Floats.Prepare({1, EConditionResultKind::Bool, FloatBytes.GetBytes()}).Error == EConditionPrepareError::None
				&& Floats.Evaluate({}, bIsResult).Error == EConditionEvalError::None && bIsResult == Comparison.second);
	}

	constexpr std::int32_t LargeInt = 16777216;
	FConditionTestBytecode ExactInt;
	ExactInt.Push(LargeInt);
	ExactInt.Push(LargeInt + 1);
	ExactInt.Append(EOp::CompareEqual);
	ExactInt.Append(EOp::Return);
	FConditionProgram Exact;
	bool bIsResult = true;
	bHasPassed &= TestTrue(TEXT("Adjacent Int32 values above exact float precision remain unequal"),
		Exact.Prepare({1, EConditionResultKind::Bool, ExactInt.GetBytes()}).Error == EConditionPrepareError::None
			&& Exact.Evaluate({}, bIsResult).Error == EConditionEvalError::None && !bIsResult);

	constexpr std::array<FComparison, 4> BooleanOps{{
		{EOp::And, false},
		{EOp::Or, true},
		{EOp::CompareEqual, false},
		{EOp::CompareNotEqual, true},
	}};
	for (const FComparison& Operation : BooleanOps)
	{
		FConditionTestBytecode Bytes;
		Bytes.Push(true);
		Bytes.Push(false);
		Bytes.Append(Operation.first);
		Bytes.Append(EOp::Return);
		FConditionProgram Program;
		bIsResult = !Operation.second;
		bHasPassed &= TestTrue(TEXT("Boolean equality and eager logical binary operations evaluate typed operands"),
			Program.Prepare({1, EConditionResultKind::Bool, Bytes.GetBytes()}).Error == EConditionPrepareError::None
				&& Program.Evaluate({}, bIsResult).Error == EConditionEvalError::None && bIsResult == Operation.second);
	}

	constexpr FConditionEventMask HighEvent = 0x80000000;
	constexpr FConditionEventMask OtherEvent = 1;
	FConditionTestBytecode Events;
	Events.AppendWord(EOp::EventSet, HighEvent);
	Events.Append(EOp::Not);
	Events.Append(EOp::Return);
	FConditionProgram EventProgram;
	FConditionContext Context;
	Context.PendingEvents = HighEvent | OtherEvent;
	bHasPassed &= TestTrue(TEXT("Event set checks the high bit and NOT negates it"),
		EventProgram.Prepare({1, EConditionResultKind::Bool, Events.GetBytes()}).Error == EConditionPrepareError::None
			&& EventProgram.Evaluate(Context, bIsResult).Error == EConditionEvalError::None && !bIsResult);
	Context.PendingEvents = OtherEvent;
	bHasPassed &= TestTrue(TEXT("An unrelated pending event is not included in the tested mask"),
		EventProgram.Evaluate(Context, bIsResult).Error == EConditionEvalError::None && bIsResult);
	return bHasPassed;
}
}

#endif
