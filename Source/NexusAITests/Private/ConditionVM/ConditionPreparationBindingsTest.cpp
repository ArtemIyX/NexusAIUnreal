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
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionPreparationBindingsTest, "NexusAI.ConditionVM.Preparation.Bindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionPreparationBindingsTest::RunTest(const FString&)
{
	using namespace Blackboard;
	using EError = EConditionPrepareError;
	constexpr FBlackboardWriterId Writer = 1;
	constexpr std::array<FBlackboardKeyDefinition, 2> AgentKeys{{
		{"Count", EBlackboardValueType::Int32, std::int32_t{1}, Writer},
		{"Ready", EBlackboardValueType::Bool, false, Writer},
	}};
	constexpr std::array<FBlackboardKeyDefinition, 1> SquadKeys{{
		{"Active", EBlackboardValueType::Bool, true, Writer},
	}};
	FBlackboardLayout Agent;
	FBlackboardLayout Squad;
	FBlackboardLayout UnpreparedLayout;
	if (!TestTrue(TEXT("Prepare distinct board kinds"),
			Agent.Prepare({EBlackboardKind::Agent, AgentKeys}).Error == EBlackboardLayoutError::None
				&& Squad.Prepare({EBlackboardKind::Squad, SquadKeys}).Error == EBlackboardLayoutError::None))
	{
		return false;
	}

	std::array<std::uint8_t, 4> Bytes{0x10, 0x04, 0x00, 0x7F};
	FConditionProgram Program;
	FConditionProgramDefinition Definition{1, EConditionResultKind::Bool, std::as_bytes(std::span{Bytes})};
	const FConditionPrepareDiagnostic MissingHash = Program.Prepare(Definition, {&Agent, nullptr});
	bool bHasPassed = TestTrue(TEXT("An Agent load needs an explicit hash and reports its operand"),
		MissingHash.Error == EError::MissingExpectedLayoutHash && MissingHash.Offset == 0
			&& MissingHash.Opcode == EConditionOpcode::LoadAgentBool && MissingHash.Operand == 4);
	Definition.AgentHash = Agent.GetHash();
	bHasPassed &= TestTrue(TEXT("Referenced layout must be supplied, prepared, and of the right board kind"),
		Program.Prepare(Definition).Error == EError::MissingLayout
			&& Program.Prepare(Definition, {&UnpreparedLayout, nullptr}).Error == EError::UnpreparedLayout
			&& Program.Prepare(Definition, {&Squad, nullptr}).Error == EError::LayoutKindMismatch);
	Definition.AgentHash = 0;
	bHasPassed &= TestTrue(TEXT("An explicitly present zero hash is checked rather than treated as absent"),
		Program.Prepare(Definition, {&Agent, nullptr}).Error == EError::LayoutHashMismatch);

	Definition.AgentHash = Agent.GetHash();
	Bytes[1] = 1;
	bHasPassed &= TestTrue(TEXT("An offset within a key is rejected"),
		Program.Prepare(Definition, {&Agent, nullptr}).Error == EError::InvalidLoadOffset);
	Bytes[1] = 0;
	bHasPassed &= TestTrue(TEXT("A matching offset with a different value type is rejected"),
		Program.Prepare(Definition, {&Agent, nullptr}).Error == EError::LoadTypeMismatch);
	Bytes[1] = 15;
	bHasPassed &= TestTrue(TEXT("An offset in stride padding is rejected"),
		Program.Prepare(Definition, {&Agent, nullptr}).Error == EError::InvalidLoadOffset && !Program.IsPrepared()
			&& Program.GetLayoutBindings().Agent == nullptr);

	constexpr std::array<std::uint8_t, 8> Both{0x10, 0x04, 0x00, 0x13, 0x00, 0x00, 0x30, 0x7F};
	Definition.Bytes = std::as_bytes(std::span{Both});
	const FConditionPrepareDiagnostic MissingSquad = Program.Prepare(Definition, {&Agent, &Squad});
	bHasPassed &= TestTrue(TEXT("Squad binding has a separate required hash and failure publishes neither board"),
		MissingSquad.Error == EError::MissingExpectedLayoutHash && MissingSquad.Offset == 3 && !Program.IsPrepared()
			&& Program.GetLayoutBindings().Agent == nullptr);
	Definition.SquadHash = Squad.GetHash();
	bHasPassed &= TestTrue(TEXT("Agent and Squad loads bind to independently prepared inputs"),
		Program.Prepare(Definition, {&Agent, &Squad}).Error == EError::None
			&& Program.GetLayoutBindings().Agent == &Agent && Program.GetLayoutBindings().Squad == &Squad);

	FBlackboardBoard Board;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Storage{};
	bHasPassed &= TestTrue(TEXT("Only initialized read-only views expose a borrowed layout identity"),
		Board.GetView().GetLayout() == nullptr && Board.Initialize(Agent, Storage) == EBlackboardAccessError::None
			&& Board.GetView().GetLayout() == &Agent);

	constexpr std::array<std::uint8_t, 3> Literal{0x01, 0x00, 0x7F};
	FConditionProgram NoLoads;
	Definition.Bytes = std::as_bytes(std::span{Literal});
	bHasPassed &= TestTrue(TEXT("Unused board declarations establish no required identities"),
		NoLoads.Prepare(Definition, {&UnpreparedLayout, nullptr}).Error == EError::None
			&& NoLoads.GetLayoutBindings().Agent == nullptr && NoLoads.GetLayoutBindings().Squad == nullptr);
	return bHasPassed;
}
}

#endif
