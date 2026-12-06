#include "ConditionVM/ConditionProgram.h"
#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>
#include <variant>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionTraceGoldenTest, "NexusAI.ConditionVM.Trace.Golden",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionTraceGoldenTest::RunTest(const FString&)
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr FBlackboardLayoutHash GoldenHash = 0x2B7D7B7C;
	constexpr std::array<FBlackboardKeyDefinition, 3> Schema{{
		{"HasThreat", EBlackboardValueType::Bool, false, Producer},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Producer},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Producer},
	}};
	constexpr std::array<std::uint8_t, 21> Code{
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
		1, EConditionResultKind::Bool, std::as_bytes(std::span{Code}), GoldenHash};
	FBlackboardLayout Layout;
	FBlackboardBoard Board;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Storage{};
	TBlackboardKey<bool> Threat;
	TBlackboardKey<float> Distance;
	FConditionProgram Program;
	if (!TestTrue(TEXT("Prepare the existing golden schema, board, producer handles and program"),
			Layout.Prepare({EBlackboardKind::Agent, Schema}).Error == EBlackboardLayoutError::None
				&& Board.Initialize(Layout, Storage) == EBlackboardAccessError::None
				&& Layout.Resolve("HasThreat", Threat) == EBlackboardAccessError::None
				&& Layout.Resolve("ThreatDistance", Distance) == EBlackboardAccessError::None
				&& Program.Prepare(Definition, {&Layout, nullptr}).Error == EConditionPrepareError::None))
	{
		return false;
	}
	const FConditionContext Context{Board.GetView(), {}};
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Defaults = Storage;
	bool bIsTraced = true;
	bool bIsOrdinary = true;
	std::array<FConditionTraceEntry, 7> Entries{};
	const FConditionTraceResult Skipped = Program.EvaluateTraced(Context, bIsTraced, Entries);
	const FConditionEvalDiagnostic OrdinarySkipped = Program.Evaluate(Context, bIsOrdinary);
	bool bHasPassed = TestTrue(TEXT("False guard records only the executed prefix and returned false"),
		Skipped.Diagnostic.Error == EConditionEvalError::None && OrdinarySkipped.Error == Skipped.Diagnostic.Error
			&& bIsTraced == bIsOrdinary && !bIsTraced && Skipped.Executed == 4 && Skipped.Written == 4
			&& !Skipped.bIsTruncated && Entries[0].Offset == 0 && Entries[0].Opcode == EConditionOpcode::LoadAgentBool
			&& Entries[0].Value == FConditionValue{false} && Entries[1].Offset == 3
			&& Entries[1].Opcode == EConditionOpcode::JumpIfFalse && Entries[1].NextOffset == 18
			&& std::holds_alternative<std::monostate>(Entries[1].Value) && Entries[2].Offset == 18
			&& Entries[2].Value == FConditionValue{false} && Entries[3].Offset == 20
			&& Entries[3].Opcode == EConditionOpcode::Return && Entries[3].Value == FConditionValue{false}
			&& Entries[4].Offset == FConditionAbi::InvalidByteOffset && Storage == Defaults);
	if (!TestTrue(TEXT("Producer publishes a nearby threat"),
			Board.Write(Threat, Producer, true) == EBlackboardAccessError::None
				&& Board.Write(Distance, Producer, 5.0F) == EBlackboardAccessError::None))
	{
		return false;
	}

	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Published = Storage;
	const FConditionTraceResult Taken = Program.EvaluateTraced(Context, bIsTraced, Entries);
	const FConditionEvalDiagnostic OrdinaryTaken = Program.Evaluate(Context, bIsOrdinary);
	bHasPassed &= TestTrue(TEXT("True guard records both float operands, branch successors and the true return"),
		Taken.Diagnostic.Error == EConditionEvalError::None && OrdinaryTaken.Error == Taken.Diagnostic.Error
			&& bIsTraced == bIsOrdinary && bIsTraced && Taken.Executed == Entries.size()
			&& Taken.Written == Entries.size() && !Taken.bIsTruncated && Entries[0].Offset == 0
			&& Entries[0].Value == FConditionValue{true} && Entries[1].Offset == 3 && Entries[1].NextOffset == 6
			&& Entries[2].Offset == 6 && Entries[2].Value == FConditionValue{5.0F} && Entries[3].Offset == 9
			&& Entries[3].Value == FConditionValue{10.0F} && Entries[4].Offset == 14
			&& Entries[4].Value == FConditionValue{true} && Entries[5].Offset == 15 && Entries[5].NextOffset == 20
			&& Entries[5].Value == FConditionValue{true} && Entries[6].Offset == 20
			&& Entries[6].Opcode == EConditionOpcode::Return && Entries[6].Value == FConditionValue{true}
			&& Storage == Published);
	return bHasPassed;
}
}

#endif
