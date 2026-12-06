#include "ConditionVM/ConditionProgram.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionEvaluationShortCircuitTest, "NexusAI.ConditionVM.Evaluation.ShortCircuit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionEvaluationShortCircuitTest::RunTest(const FString&)
{
	using namespace Blackboard;
	using EError = EConditionEvalError;
	constexpr FConditionEventMask Event = 1;
	constexpr std::array<std::uint8_t, 31> DivideOrFalse{
		0x33,
		1,
		0,
		0,
		0,
		0x41,
		20,
		0,
		0x03,
		0,
		0,
		0x80,
		0x3F,
		0x03,
		0,
		0,
		0,
		0,
		0x2B,
		0x03,
		0,
		0,
		0,
		0,
		0x22,
		0x40,
		2,
		0,
		0x01,
		0,
		0x7F,
	};
	FConditionProgram Divide;
	if (!TestTrue(TEXT("Prepare a short-circuited dangerous arithmetic operation"),
			Divide.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{DivideOrFalse})}).Error
				== EConditionPrepareError::None))
	{
		return false;
	}
	bool bIsResult = true;
	const bool bHasSkippedDivision = Divide.Evaluate({}, bIsResult).Error == EError::None && !bIsResult;
	bIsResult = true;
	const FConditionEvalDiagnostic Division = Divide.Evaluate({{}, {}, Event}, bIsResult);
	bool bHasPassed = TestTrue(TEXT("The condition controls whether division executes or is bypassed"),
		bHasSkippedDivision && Division.Error == EError::DivisionByZero && Division.Offset == 18 && bIsResult);

	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::array<FBlackboardKeyDefinition, 1> Schema{{
		{"Bit", EBlackboardValueType::Bool, false, Producer},
	}};
	constexpr std::array<std::uint8_t, 17> LoadOrTrue{
		0x33,
		1,
		0,
		0,
		0,
		0x42,
		6,
		0,
		0x10,
		0,
		0,
		0x40,
		2,
		0,
		0x01,
		1,
		0x7F,
	};
	FBlackboardLayout Layout;
	FBlackboardBoard Board;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Storage{};
	FConditionProgram Load;
	if (!TestTrue(TEXT("Bind a required board used by only one reachable branch"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Board.Initialize(Layout, Storage) == EBlackboardAccessError::None
				&& Load.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{LoadOrTrue}), Layout.GetHash()},
						   {&Layout, nullptr})
						   .Error
					   == EConditionPrepareError::None))
	{
		return false;
	}
	Storage[0] = std::byte{2};
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Malformed = Storage;
	bIsResult = false;
	bHasPassed &= TestTrue(TEXT("Preflight requires an input even when its branch will not execute"),
		Load.Evaluate({{}, {}, Event}, bIsResult).Error == EError::MissingAgentView && !bIsResult);
	bHasPassed &= TestTrue(TEXT("A present view with broken data is read only when the branch executes"),
		Load.Evaluate({Board.GetView(), {}, Event}, bIsResult).Error == EError::None && bIsResult
			&& Load.Evaluate({Board.GetView(), {}, 0}, bIsResult).Error == EError::BlackboardReadFailed && bIsResult
			&& Storage == Malformed);
	return bHasPassed;
}
}

#endif
