#include "ConditionVM/ConditionProgram.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionEvaluationViewsTest, "NexusAI.ConditionVM.Evaluation.Views",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionEvaluationViewsTest::RunTest(const FString&)
{
	using namespace Blackboard;
	using EError = EConditionEvalError;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr std::array<FBlackboardKeyDefinition, 3> AgentKeys{{
		{"Count", EBlackboardValueType::Int32, std::int32_t{1}, Producer},
		{"Weight", EBlackboardValueType::Float32, 5.0F, Producer},
		{"Ready", EBlackboardValueType::Bool, true, Producer},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 3> SquadKeys{{
		{"Count", EBlackboardValueType::Int32, std::int32_t{2}, Producer},
		{"Weight", EBlackboardValueType::Float32, 3.0F, Producer},
		{"Ready", EBlackboardValueType::Bool, true, Producer},
	}};
	FBlackboardLayout AgentLayout;
	FBlackboardLayout SquadLayout;
	FBlackboardLayout ForeignAgentLayout;
	FBlackboardLayout ForeignSquadLayout;
	if (!TestTrue(TEXT("Prepare both board kinds and a distinct same-hash copy of each"),
			AgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
				&& SquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None
				&& ForeignAgentLayout.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
				&& ForeignSquadLayout.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None
				&& ForeignAgentLayout.GetHash() == AgentLayout.GetHash()
				&& ForeignSquadLayout.GetHash() == SquadLayout.GetHash()))
	{
		return false;
	}

	FBlackboardBoard Agent;
	FBlackboardBoard Squad;
	FBlackboardBoard ForeignAgent;
	FBlackboardBoard ForeignSquad;
	using FStorage = std::array<std::byte, FBlackboardAbi::StrideAlignment>;
	FStorage AgentBytes{};
	FStorage SquadBytes{};
	FStorage ForeignAgentBytes{};
	FStorage ForeignSquadBytes{};
	constexpr std::array<std::uint8_t, 24> Code{
		0x11,
		0,
		0,
		0x14,
		0,
		0,
		0x20,
		0x13,
		8,
		0,
		0x30,
		0x10,
		8,
		0,
		0x30,
		0x12,
		4,
		0,
		0x15,
		4,
		0,
		0x22,
		0x30,
		0x7F,
	};
	const FConditionProgramDefinition Definition{
		1,
		EConditionResultKind::Bool,
		std::as_bytes(std::span{Code}),
		AgentLayout.GetHash(),
		SquadLayout.GetHash(),
	};
	FConditionProgram Program;
	if (!TestTrue(TEXT("Initialize board storage and bind a program that executes all six load types"),
			Agent.Initialize(AgentLayout, AgentBytes) == EBlackboardAccessError::None
				&& Squad.Initialize(SquadLayout, SquadBytes) == EBlackboardAccessError::None
				&& ForeignAgent.Initialize(ForeignAgentLayout, ForeignAgentBytes) == EBlackboardAccessError::None
				&& ForeignSquad.Initialize(ForeignSquadLayout, ForeignSquadBytes) == EBlackboardAccessError::None
				&& Program.Prepare(Definition, {&AgentLayout, &SquadLayout}).Error == EConditionPrepareError::None))
	{
		return false;
	}
	const FStorage AgentDefault = AgentBytes;
	const FStorage SquadDefault = SquadBytes;
	const FConditionContext Context{Agent.GetView(), Squad.GetView()};
	bool bIsResult = false;
	float WrongResult = -5.0F;
	FConditionProgram Unprepared;
	bool bHasPassed = TestTrue(TEXT("Unprepared programs and mismatched result types preserve sentinels"),
		Unprepared.Evaluate({}, bIsResult).Error == EError::UnpreparedProgram && !bIsResult
			&& Program.Evaluate(Context, WrongResult).Error == EError::ResultKindMismatch && WrongResult == -5.0F);
	bHasPassed &= TestTrue(TEXT("Every required board needs a supplied view with the exact bound identity"),
		Program.Evaluate({{}, Context.Squad}, bIsResult).Error == EError::MissingAgentView && !bIsResult
			&& Program.Evaluate({Context.Agent, {}}, bIsResult).Error == EError::MissingSquadView && !bIsResult
			&& Program.Evaluate({ForeignAgent.GetView(), Context.Squad}, bIsResult).Error == EError::AgentLayoutMismatch
			&& !bIsResult
			&& Program.Evaluate({Context.Agent, ForeignSquad.GetView()}, bIsResult).Error == EError::SquadLayoutMismatch
			&& !bIsResult && AgentBytes == AgentDefault && SquadBytes == SquadDefault);
	bHasPassed &= TestTrue(TEXT("Read exact Bool, Int32, and Float32 data from both matching boards"),
		Program.Evaluate(Context, bIsResult).Error == EError::None && bIsResult && AgentBytes == AgentDefault
			&& SquadBytes == SquadDefault);

	constexpr FBlackboardOffset ReadyOffset = 8;
	AgentBytes[ReadyOffset] = std::byte{2};
	const FStorage BadBoolBytes = AgentBytes;
	bIsResult = false;
	const FConditionEvalDiagnostic BadBool = Program.Evaluate(Context, bIsResult);
	bHasPassed &=
		TestTrue(TEXT("Read failure reports exact Agent opcode and retains Blackboard error and caller bytes"),
			BadBool.Error == EError::BlackboardReadFailed && BadBool.Opcode == EConditionOpcode::LoadAgentBool
				&& BadBool.Offset == 11 && BadBool.BlackboardError == EBlackboardAccessError::InvalidValue && !bIsResult
				&& AgentBytes == BadBoolBytes && SquadBytes == SquadDefault);
	AgentBytes = AgentDefault;

	constexpr FBlackboardOffset WeightOffset = 4;
	constexpr std::array<std::byte, 4> Infinity{std::byte{0}, std::byte{0}, std::byte{0x80}, std::byte{0x7F}};
	std::copy(Infinity.begin(), Infinity.end(), SquadBytes.begin() + WeightOffset);
	const FStorage BadFloatBytes = SquadBytes;
	const FConditionEvalDiagnostic BadFloat = Program.Evaluate(Context, bIsResult);
	bHasPassed &= TestTrue(TEXT("Nonfinite input has its own diagnostic and preserves both boards and result"),
		BadFloat.Error == EError::NonFiniteInput && BadFloat.Opcode == EConditionOpcode::LoadSquadFloat32
			&& BadFloat.Offset == 18 && BadFloat.BlackboardError == EBlackboardAccessError::InvalidValue && !bIsResult
			&& AgentBytes == AgentDefault && SquadBytes == BadFloatBytes);
	return bHasPassed;
}
}

#endif
