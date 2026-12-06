#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>
#include <tuple>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionPreparationControlFlowTest, "NexusAI.ConditionVM.Preparation.ControlFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionPreparationControlFlowTest::RunTest(const FString&)
{
	using EError = EConditionPrepareError;
	using FCase = std::tuple<EError, FConditionByteOffset, std::vector<std::uint8_t>>;
	const std::array<FCase, 10> Cases{{
		{EError::StackUnderflow, 0, {0x32, 0x7F}},
		{EError::StackUnderflow, 2, {0x01, 0x01, 0x30, 0x7F}},
		{EError::StackTypeMismatch, 10, {0x02, 0, 0, 0, 0, 0x03, 0, 0, 0, 0, 0x24, 0x7F}},
		{EError::StackTypeMismatch, 4, {0x01, 0x01, 0x01, 0x00, 0x20, 0x7F}},
		{EError::StackTypeMismatch, 5, {0x02, 0, 0, 0, 0, 0x41, 0x01, 0, 0x32, 0x7F}},
		{EError::UnreachableInstruction, 3, {0x40, 0x02, 0x00, 0x01, 0x01, 0x01, 0x00, 0x7F}},
		{EError::StackJoinMismatch, 7, {0x01, 0x01, 0x41, 0x04, 0x00, 0x01, 0x00, 0x01, 0x01, 0x7F}},
		{EError::StackJoinMismatch, 10,
			{0x01, 0x01, 0x42, 0x05, 0x00, 0x01, 0x00, 0x40, 0x05, 0x00, 0x03, 0, 0, 0, 0, 0x7F}},
		{EError::InvalidReturnStack, 0, {0x7F}},
		{EError::InvalidReturnStack, 5, {0x02, 0, 0, 0, 0, 0x7F}},
	}};
	FConditionProgram Program;
	bool bHasPassed = true;
	for (const FCase& Case : Cases)
	{
		const std::vector<std::uint8_t>& Bytes = std::get<2>(Case);
		const FConditionPrepareDiagnostic Diagnostic =
			Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Bytes})});
		bHasPassed &= TestTrue(FString::Printf(TEXT("Reject ill-typed or unreachable graph path %u"),
								   static_cast<unsigned>(std::get<0>(Case))),
			Diagnostic.Error == std::get<0>(Case) && Diagnostic.Offset == std::get<1>(Case) && !Program.IsPrepared()
				&& Program.GetInstructionCount() == 0);
	}

	constexpr std::array<std::uint8_t, 17> Joined{
		0x01,
		0x01,
		0x01,
		0x00,
		0x42,
		0x05,
		0x00,
		0x01,
		0x00,
		0x40,
		0x02,
		0x00,
		0x01,
		0x01,
		0x24,
		0x32,
		0x7F,
	};
	bHasPassed &= TestTrue(TEXT("Typed join keeps a shared lower-stack value and accepts both successors"),
		Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Joined})}).Error == EError::None
			&& Program.GetMaxStackDepth() == 2 && Program.GetInstructionCount() == 9);
	return bHasPassed;
}
}

#endif
