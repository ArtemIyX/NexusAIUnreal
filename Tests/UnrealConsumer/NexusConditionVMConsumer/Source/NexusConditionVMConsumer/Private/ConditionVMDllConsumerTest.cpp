#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"
#include "Misc/AutomationTest.h"

#include <array>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionVMDllConsumerTest, "NexusAI.External.ConditionVMDll",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionVMDllConsumerTest::RunTest(const FString&)
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr float PublishedScore = 7.5F;
	constexpr std::array<FBlackboardKeyDefinition, 2> Keys{{
		{"IsReady", EBlackboardValueType::Bool, false, Producer},
		{"Score", EBlackboardValueType::Float32, 0.0F, Producer},
	}};
	constexpr std::array<std::uint8_t, 4> BoolCode{0x10, 4, 0, 0x7F};
	constexpr std::array<std::uint8_t, 4> FloatCode{0x12, 0, 0, 0x7F};
	constexpr EBlackboardAccessError Ok = EBlackboardAccessError::None;
	FBlackboardLayout Layout;
	FBlackboardBoard Board;
	TBlackboardKey<bool> Ready;
	TBlackboardKey<float> Score;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Bytes{};
	if (!TestTrue(TEXT("Prepare and populate the Blackboard through its runtime DLL"),
			Layout.Prepare({EBlackboardKind::Agent, Keys}).Error == EBlackboardLayoutError::None
				&& Board.Initialize(Layout, Bytes) == Ok && Layout.Resolve("IsReady", Ready) == Ok
				&& Layout.Resolve("Score", Score) == Ok && Board.Write(Ready, Producer, true) == Ok
				&& Board.Write(Score, Producer, PublishedScore) == Ok))
	{
		return false;
	}

	FConditionProgram BoolProgram;
	FConditionProgram FloatProgram;
	const FBlackboardLayoutHash Hash = Layout.GetHash();
	const FConditionLayoutBindings Binding{&Layout};
	constexpr FConditionAbiVersion Version = FConditionAbi::Version;
	const FConditionProgramDefinition BoolDefinition{
		Version, EConditionResultKind::Bool, std::as_bytes(std::span{BoolCode}), Hash};
	const FConditionProgramDefinition FloatDefinition{
		Version, EConditionResultKind::Float32, std::as_bytes(std::span{FloatCode}), Hash};
	if (!TestTrue(TEXT("Prepare both programs through the Condition VM runtime DLL"),
			BoolProgram.Prepare(BoolDefinition, Binding).Error == EConditionPrepareError::None
				&& FloatProgram.Prepare(FloatDefinition, Binding).Error == EConditionPrepareError::None))
	{
		return false;
	}

	FConditionInstructionInfo Info;
	const bool bHasMetadata = TestTrue(TEXT("Query the VM instruction metadata from the independent Editor module"),
		BoolProgram.GetInstructionCount() == 2 && BoolProgram.GetInstructionInfo(0, Info)
			&& Info.Opcode == EConditionOpcode::LoadAgentBool
			&& BoolProgram.GetPreparedStorageBytes() > sizeof(BoolProgram));
	const FConditionContext Context{Board.GetView(), {}};
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Snapshot = Bytes;
	bool bIsReady = false;
	float ScoreValue = 0.0F;
	const bool bHasResults = TestTrue(TEXT("Call both typed ordinary evaluation exports"),
		BoolProgram.Evaluate(Context, bIsReady).Error == EConditionEvalError::None && bIsReady
			&& FloatProgram.Evaluate(Context, ScoreValue).Error == EConditionEvalError::None
			&& ScoreValue == PublishedScore);

	bIsReady = false;
	ScoreValue = 0.0F;
	std::array<FConditionTraceEntry, 2> BoolTrace{};
	std::array<FConditionTraceEntry, 2> FloatTrace{};
	const FConditionTraceResult BoolResult = BoolProgram.EvaluateTraced(Context, bIsReady, BoolTrace);
	const FConditionTraceResult FloatResult = FloatProgram.EvaluateTraced(Context, ScoreValue, FloatTrace);
	const bool bHasTraces = TestTrue(TEXT("Call both typed traced exports and retain Blackboard bytes"),
		BoolResult.Diagnostic.Error == EConditionEvalError::None && bIsReady
			&& FloatResult.Diagnostic.Error == EConditionEvalError::None && ScoreValue == PublishedScore
			&& BoolResult.Written == BoolTrace.size() && FloatResult.Written == FloatTrace.size()
			&& BoolTrace.back().Value == FConditionValue{true}
			&& FloatTrace.back().Value == FConditionValue{PublishedScore} && Bytes == Snapshot);
	return bHasMetadata && bHasResults && bHasTraces;
}
}
#endif
