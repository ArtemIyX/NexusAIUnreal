#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionPreparationLimitsTest, "NexusAI.ConditionVM.Preparation.Limits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionPreparationLimitsTest::RunTest(const FString&)
{
	using EError = EConditionPrepareError;
	constexpr std::uint8_t PushBool = 0x01;
	constexpr std::uint8_t Not = 0x32;
	constexpr std::uint8_t And = 0x30;
	constexpr std::uint8_t Return = 0x7F;
	constexpr std::array<std::uint8_t, FConditionAbi::MaxBytecodeBytes + 1> Oversized{};
	FConditionProgram Unprepared;
	const FConditionPrepareDiagnostic TooManyBytes =
		Unprepared.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Oversized})});
	bool bHasPassed = TestTrue(TEXT("Oversized byte span is rejected before decoding"),
		TooManyBytes.Error == EError::ByteLimitExceeded && TooManyBytes.Limit == FConditionAbi::MaxBytecodeBytes);
	bHasPassed &= TestTrue(TEXT("An exactly capped span reaches normal decoding"),
		Unprepared
				.Prepare({1, EConditionResultKind::Bool,
					std::as_bytes(std::span{Oversized}.first(FConditionAbi::MaxBytecodeBytes))})
				.Error
			== EError::UnknownOpcode);

	std::vector<std::uint8_t> Instructions{PushBool, 1};
	Instructions.insert(Instructions.end(), FConditionAbi::MaxInstructions - 2, Not);
	Instructions.push_back(Return);
	FConditionProgram AtInstructionLimit;
	bHasPassed &= TestTrue(TEXT("Exactly the instruction cap prepares successfully"),
		AtInstructionLimit.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Instructions})}).Error
				== EError::None
			&& AtInstructionLimit.GetInstructionCount() == FConditionAbi::MaxInstructions);
	Instructions.insert(Instructions.end() - 1, Not);
	const FConditionPrepareDiagnostic TooManyInstructions =
		Unprepared.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Instructions})});
	bHasPassed &= TestTrue(TEXT("Reject the next instruction before exceeding the decoded cap"),
		TooManyInstructions.Error == EError::InstructionLimitExceeded
			&& TooManyInstructions.Offset == FConditionAbi::MaxInstructions + 1
			&& TooManyInstructions.Opcode == EConditionOpcode::Return
			&& TooManyInstructions.Limit == FConditionAbi::MaxInstructions);

	std::vector<std::uint8_t> Stack;
	for (FConditionStackDepth Index = 0; Index < FConditionAbi::MaxStackSlots; ++Index)
	{
		Stack.push_back(PushBool);
		Stack.push_back(1);
	}
	Stack.insert(Stack.end(), FConditionAbi::MaxStackSlots - 1, And);
	Stack.push_back(Return);
	FConditionProgram AtStackLimit;
	bHasPassed &= TestTrue(TEXT("Exactly the stack cap prepares successfully"),
		AtStackLimit.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Stack})}).Error == EError::None
			&& AtStackLimit.GetMaxStackDepth() == FConditionAbi::MaxStackSlots);
	Stack.insert(Stack.begin(), {PushBool, 0});
	Stack.insert(Stack.end() - 1, And);
	const FConditionPrepareDiagnostic TooDeep =
		Unprepared.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Stack})});
	bHasPassed &= TestTrue(TEXT("The push beyond the verified stack limit is rejected"),
		TooDeep.Error == EError::StackOverflow && TooDeep.Offset == FConditionAbi::MaxStackSlots * 2
			&& TooDeep.Limit == FConditionAbi::MaxStackSlots && !Unprepared.IsPrepared());
	return bHasPassed;
}
}

#endif
