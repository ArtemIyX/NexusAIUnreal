#include "ConditionVM/ConditionProgram.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionPreparationGoldenTest, "NexusAI.ConditionVM.Preparation.Golden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionPreparationGoldenTest::RunTest(const FString&)
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Perception = 1;
	constexpr FBlackboardWriterId Combat = 2;
	constexpr FBlackboardLayoutHash GoldenHash = 0x2B7D7B7C;
	constexpr std::array<FBlackboardKeyDefinition, 3> Schema{{
		{"HasThreat", EBlackboardValueType::Bool, false, Perception},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Perception},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Combat},
	}};
	FBlackboardLayout Layout;
	if (!TestTrue(TEXT("Prepare the existing golden Blackboard ABI"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Layout.GetHash() == GoldenHash))
	{
		return false;
	}

	FConditionProgram Program;
	{
		constexpr std::array<std::uint8_t, 21> Golden{
			0x10,
			0x08,
			0x00,
			0x41,
			0x0C,
			0x00,
			0x12,
			0x04,
			0x00,
			0x03,
			0x00,
			0x00,
			0x20,
			0x41,
			0x20,
			0x40,
			0x02,
			0x00,
			0x01,
			0x00,
			0x7F,
		};
		const FConditionProgramDefinition Definition{
			1, EConditionResultKind::Bool, std::as_bytes(std::span{Golden}), GoldenHash};
		if (!TestTrue(TEXT("Prepare the golden short-circuit byte vector"),
				Program.Prepare(Definition, {&Layout, nullptr}).Error == EConditionPrepareError::None))
		{
			return false;
		}
	}
	bool bHasPassed = TestTrue(TEXT("Prepared object owns instructions and retains only its exact input layout"),
		Program.IsPrepared() && Program.GetResultKind() == EConditionResultKind::Bool
			&& Program.GetInstructionCount() == 8 && Program.GetMaxStackDepth() == 2
			&& Program.GetLayoutBindings().Agent == &Layout && Program.GetLayoutBindings().Squad == nullptr
			&& Program.GetPreparedStorageBytes() > sizeof(Program));

	constexpr FConditionByteOffset Unused = FConditionAbi::InvalidByteOffset;
	constexpr std::array<FConditionInstructionInfo, 8> Expected{{
		{0, EConditionOpcode::LoadAgentBool, Unused},
		{3, EConditionOpcode::JumpIfFalse, 18},
		{6, EConditionOpcode::LoadAgentFloat32, Unused},
		{9, EConditionOpcode::PushFloat32, Unused},
		{14, EConditionOpcode::CompareLess, Unused},
		{15, EConditionOpcode::Jump, 20},
		{18, EConditionOpcode::PushBool, Unused},
		{20, EConditionOpcode::Return, Unused},
	}};
	FConditionInstructionInfo Info;
	for (FConditionInstructionIndex Index = 0; Index < Expected.size(); ++Index)
	{
		bHasPassed &= TestTrue(TEXT("Decoded instruction has the expected start, opcode, and branch destination"),
			Program.GetInstructionInfo(Index, Info) && Info.Offset == Expected[Index].Offset
				&& Info.Opcode == Expected[Index].Opcode
				&& Info.BranchTargetOffset == Expected[Index].BranchTargetOffset);
	}
	bHasPassed &= TestTrue(TEXT("Invalid instruction query preserves output"),
		!Program.GetInstructionInfo(Program.GetInstructionCount(), Info) && Info.Opcode == EConditionOpcode::Return
			&& Info.Offset == 20);
	bHasPassed &= TestTrue(TEXT("Sealed program rejects replacement"),
		Program.Prepare({}).Error == EConditionPrepareError::AlreadyPrepared && Program.GetInstructionCount() == 8);
	return bHasPassed;
}
}

#endif
