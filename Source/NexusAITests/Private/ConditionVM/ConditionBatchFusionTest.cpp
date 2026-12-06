#include "ConditionBatchFixture.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchFusionTest, "NexusAI.ConditionVM.Batch.Fusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionBatchFusionTest::RunTest(const FString&)
{
	constexpr std::size_t LaneCount = 17;
	FConditionBatchFixture Fixture;
	FConditionBatchFixture BranchFixture;
	if (!TestTrue(TEXT("Prepare branchless and branching fixtures"),
			Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount)
				&& BranchFixture.Prepare(EConditionBatchWorkload::ShortCircuit, LaneCount)))
	{
		return false;
	}
	const FConditionProgram& Program = Fixture.GetProgram();
	const FConditionProgram& Branch = BranchFixture.GetProgram();
	FConditionInstructionInfo BranchInfo;
	bool bHasPassed =
		TestTrue(TEXT("Preparation recognizes typed comparisons and logical groups only without branches"),
			Program.GetInstructionCount() == 16 && Program.GetBatchFusionCount() == 4
				&& Branch.GetBatchFusionCount() == 0 && Branch.GetInstructionInfo(1, BranchInfo)
				&& BranchInfo.Opcode == EConditionOpcode::JumpIfFalse && BranchInfo.BranchTargetOffset == 18);

	std::array<FConditionBatchLane<bool>, LaneCount> Lanes{};
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts();
	if (!TestTrue(TEXT("Evaluate full packets and a scalar tail"), Program.EvaluateBatch(Contexts, Lanes)))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		bool bIsScalar = false;
		const FConditionEvalDiagnostic Scalar = Program.Evaluate(Contexts[Index], bIsScalar);
		bHasPassed &= TestTrue(TEXT("Fused Bool, Int32 and Float32 operations preserve the scalar result"),
			Scalar.Error == EConditionEvalError::None && Lanes[Index].Diagnostic.Error == Scalar.Error
				&& Lanes[Index].Value == bIsScalar);
	}

	std::array<FConditionTraceEntry, 16> Trace{};
	bool bIsTraced = !Lanes[0].Value;
	const FConditionTraceResult Explanation = Program.EvaluateTraced(Contexts.front(), bIsTraced, Trace);
	bHasPassed &= TestTrue(TEXT("Tracing retains every original operation and byte offset"),
		Explanation.Diagnostic.Error == EConditionEvalError::None && Explanation.Executed == Trace.size()
			&& Explanation.Written == Trace.size() && !Explanation.bIsTruncated && bIsTraced == Lanes[0].Value
			&& Trace[0].Offset == 0 && Trace[0].Opcode == EConditionOpcode::LoadAgentBool && Trace[1].Offset == 3
			&& Trace[1].Opcode == EConditionOpcode::LoadSquadBool && Trace[2].Offset == 6
			&& Trace[2].Opcode == EConditionOpcode::And);

	const FConditionLayoutBindings Layouts = Program.GetLayoutBindings();
	constexpr std::size_t FaultLane = 4;
	constexpr std::size_t UnalignedPrefix = 1;
	constexpr std::size_t AgentFlagOffset = 12;
	constexpr std::size_t SquadFlagOffset = 8;
	std::byte& Agent =
		Fixture.GetMutableAgentBytes()[UnalignedPrefix + FaultLane * Layouts.Agent->GetStride() + AgentFlagOffset];
	std::byte& Squad =
		Fixture.GetMutableSquadBytes()[UnalignedPrefix + FaultLane * Layouts.Squad->GetStride() + SquadFlagOffset];
	const std::byte OriginalAgent = Agent;
	const std::byte OriginalSquad = Squad;
	const bool bWasHealthy = Lanes[0].Value;
	Agent = std::byte{2};
	Squad = std::byte{2};
	Lanes[FaultLane].Value = true;
	bHasPassed &=
		TestTrue(TEXT("Two malformed inputs replay with the first authored fault and preserve the failed value"),
			Program.EvaluateBatch(Contexts, Lanes) && Lanes[FaultLane].Value
				&& Lanes[FaultLane].Diagnostic.Error == EConditionEvalError::BlackboardReadFailed
				&& Lanes[FaultLane].Diagnostic.BlackboardError == Blackboard::EBlackboardAccessError::InvalidValue
				&& Lanes[FaultLane].Diagnostic.Offset == 0
				&& Lanes[FaultLane].Diagnostic.Opcode == EConditionOpcode::LoadAgentBool
				&& Lanes[0].Diagnostic.Error == EConditionEvalError::None && Lanes[0].Value == bWasHealthy);
	Agent = OriginalAgent;
	bHasPassed &= TestTrue(TEXT("Scalar replay locates a malformed second fused input at its original byte offset"),
		Program.EvaluateBatch(Contexts, Lanes) && Lanes[FaultLane].Value
			&& Lanes[FaultLane].Diagnostic.Error == EConditionEvalError::BlackboardReadFailed
			&& Lanes[FaultLane].Diagnostic.Offset == 3
			&& Lanes[FaultLane].Diagnostic.Opcode == EConditionOpcode::LoadSquadBool);
	Squad = OriginalSquad;

	constexpr std::array<std::uint8_t, 12> LogicalCode{0x10, 12, 0, 0x32, 0x13, 8, 0, 0x01, 1, 0x25, 0x31, 0x7F};
	const FConditionProgramDefinition LogicalDefinition{FConditionAbi::Version, EConditionResultKind::Bool,
		std::as_bytes(std::span{LogicalCode}), Layouts.Agent->GetHash(), Layouts.Squad->GetHash()};
	FConditionProgram Logical;
	bHasPassed &= TestTrue(TEXT("Load with NOT and Bool comparison with OR fuse without changing operand order"),
		Logical.Prepare(LogicalDefinition, Layouts).Error == EConditionPrepareError::None
			&& Logical.GetBatchFusionCount() == 2 && Logical.EvaluateBatch(Contexts, Lanes)
			&& Lanes[0].Diagnostic.Error == EConditionEvalError::None && Lanes[0].Value
			&& Lanes[1].Diagnostic.Error == EConditionEvalError::None && !Lanes[1].Value);
	return bHasPassed;
}
}

#endif
