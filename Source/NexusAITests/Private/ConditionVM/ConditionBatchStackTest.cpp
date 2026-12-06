#include "ConditionTestBytecode.h"
#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchStackTest, "NexusAI.ConditionVM.Batch.Stack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionBatchStackTest::RunTest(const FString&)
{
	using EOp = EConditionOpcode;
	constexpr std::size_t LaneCount = 17;
	constexpr FConditionStackDepth Depth = FConditionAbi::MaxStackSlots;
	FConditionTestBytecode Scalars;
	Scalars.Push(100.0F);
	for (FConditionStackDepth Index = 1; Index < Depth - 1; ++Index)
	{
		Scalars.Push(static_cast<float>(Index));
	}
	Scalars.Push(-static_cast<float>(Depth - 1));
	Scalars.Append(EOp::Abs);
	for (FConditionStackDepth Index = 1; Index < Depth; ++Index)
	{
		Scalars.Append(EOp::Subtract);
	}
	Scalars.Push(0.5F);
	Scalars.Append(EOp::Subtract);
	Scalars.Append(EOp::Return);

	std::array<FConditionContext, LaneCount> Contexts{};
	std::array<FConditionBatchLane<float>, LaneCount> FloatLanes{};
	FConditionProgram FloatProgram;
	if (!TestTrue(TEXT("Prepare and evaluate a maximum-depth Float32 stack with a later push after unwinding"),
			FloatProgram.Prepare({FConditionAbi::Version, EConditionResultKind::Float32, Scalars.GetBytes()}).Error
					== EConditionPrepareError::None
				&& FloatProgram.GetMaxStackDepth() == Depth && FloatProgram.EvaluateBatch(Contexts, FloatLanes)))
	{
		return false;
	}
	constexpr float ExpectedFloat = 91.5F;
	bool bHasPassed = true;
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		float Scalar = 0.0F;
		const FConditionEvalDiagnostic Diagnostic = FloatProgram.Evaluate(Contexts[Index], Scalar);
		bHasPassed &= TestTrue(TEXT("Unwinding distinct spill values preserves subtraction order and exact bits"),
			Diagnostic.Error == EConditionEvalError::None && Scalar == ExpectedFloat
				&& FloatLanes[Index].Diagnostic.Error == Diagnostic.Error
				&& std::bit_cast<std::uint32_t>(FloatLanes[Index].Value) == std::bit_cast<std::uint32_t>(Scalar));
	}

	FConditionTestBytecode BoolCode;
	for (FConditionStackDepth Index = 0; Index < Depth; ++Index)
	{
		BoolCode.AppendWord(EOp::EventSet, FConditionEventMask{1} << Index);
	}
	for (FConditionStackDepth Index = 1; Index < Depth; ++Index)
	{
		BoolCode.Append(EOp::And);
	}
	BoolCode.Append(EOp::Not);
	BoolCode.Append(EOp::Return);
	constexpr FConditionEventMask AllEvents = (FConditionEventMask{1} << Depth) - 1;
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		Contexts[Index].PendingEvents = Index % 2 == 0 ? AllEvents : AllEvents - 1;
	}
	FConditionProgram BoolProgram;
	std::array<FConditionBatchLane<bool>, LaneCount> BoolLanes{};
	if (!TestTrue(TEXT("Fill and unwind a maximum-depth Boolean stack with varying lane masks"),
			BoolProgram.Prepare({FConditionAbi::Version, EConditionResultKind::Bool, BoolCode.GetBytes()}).Error
					== EConditionPrepareError::None
				&& BoolProgram.GetMaxStackDepth() == Depth && BoolProgram.EvaluateBatch(Contexts, BoolLanes)))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		const bool bIsExpected = Index % 2 != 0;
		bHasPassed &= TestTrue(TEXT("Boolean cache and spill operations preserve full packets and a scalar tail"),
			BoolLanes[Index].Diagnostic.Error == EConditionEvalError::None && BoolLanes[Index].Value == bIsExpected);
	}
	return bHasPassed;
}
}
#endif
