#include "ConditionVM/ConditionProgram.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchUniformBranchesTest, "NexusAI.ConditionVM.Batch.UniformBranches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionBatchUniformBranchesTest::RunTest(const FString&)
{
	using EKind = EConditionResultKind;
	using EOp = EConditionOpcode;
	constexpr std::uint8_t Event = 1;
	constexpr std::uint8_t BytesToTaken = 5;
	constexpr std::uint8_t BytesToReturn = 2;
	constexpr std::size_t PacketWidth = 8;
	constexpr std::size_t Count = PacketWidth * 3;
	constexpr std::array Conditions{EOp::JumpIfFalse, EOp::JumpIfTrue};
	std::array<FConditionContext, Count> Contexts{};
	for (std::size_t Lane = 0; Lane < Count; ++Lane)
	{
		Contexts[Lane].PendingEvents = Lane < PacketWidth || (Lane >= PacketWidth * 2 && Lane % 2 == 0) ? Event : 0;
	}

	bool bHasPassed = true;
	for (const EOp Condition : Conditions)
	{
		const std::uint8_t Code[]{static_cast<std::uint8_t>(EOp::EventSet), Event, 0, 0, 0,
			static_cast<std::uint8_t>(Condition), BytesToTaken, 0, static_cast<std::uint8_t>(EOp::PushBool), 0,
			static_cast<std::uint8_t>(EOp::Jump), BytesToReturn, 0, static_cast<std::uint8_t>(EOp::PushBool), 1,
			static_cast<std::uint8_t>(EOp::Return)};
		FConditionProgram Program;
		std::array<FConditionBatchLane<bool>, Count> Results{};
		if (!TestTrue(TEXT("Prepare and evaluate both uniform outcomes and one mixed packet"),
				Program.Prepare({FConditionAbi::Version, EKind::Bool, std::as_bytes(std::span{Code})}).Error
						== EConditionPrepareError::None
					&& Program.EvaluateBatch(Contexts, Results)))
		{
			return false;
		}
		for (std::size_t Lane = 0; Lane < Count; ++Lane)
		{
			const bool bHasEvent = Contexts[Lane].PendingEvents != 0;
			const bool bIsTaken = bHasEvent == (Condition == EOp::JumpIfTrue);
			bHasPassed &= TestTrue(TEXT("Each lane returns the value of its selected branch"),
				Results[Lane].Diagnostic.Error == EConditionEvalError::None && Results[Lane].Value == bIsTaken);
		}
	}
	return bHasPassed;
}
}
#endif
