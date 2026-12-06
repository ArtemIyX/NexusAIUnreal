#include "Blackboard/BlackboardLayout.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <limits>
#include <string>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::Blackboard::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBlackboardLayoutLimitsTest, "NexusAI.Blackboard.Layout.Limits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FBlackboardLayoutLimitsTest::RunTest(const FString&)
{
	constexpr FBlackboardWriterId Writer = 1;
	constexpr std::size_t WordBytes = sizeof(std::int32_t);
	constexpr std::size_t MaxStride = std::numeric_limits<FBlackboardSize>::max();
	constexpr std::size_t StrideKeys = MaxStride / WordBytes;
	std::vector<std::string> Names;
	std::vector<FBlackboardKeyDefinition> Keys;
	Names.reserve(StrideKeys);
	Keys.reserve(StrideKeys);
	for (std::size_t Index = 0; Index < StrideKeys; ++Index)
	{
		Names.push_back(std::to_string(Index));
		Keys.push_back({Names.back(), EBlackboardValueType::Int32, std::int32_t{0}, Writer});
	}
	const std::span<const FBlackboardKeyDefinition> Input{Keys};
	FBlackboardLayout Agent;
	FBlackboardLayout Squad;
	const FBlackboardLayoutDiagnostic TooMany =
		Agent.Prepare({EBlackboardKind::Agent, Input.first(FBlackboardAbi::DefaultKeyLimit + 1)});
	bool bHasPassed = TestTrue(TEXT("Default key limit is enforced before packing"),
		TooMany.Error == EBlackboardLayoutError::TooManyKeys && TooMany.Limit == FBlackboardAbi::DefaultKeyLimit);

	const FBlackboardLayoutDiagnostic TooLarge =
		Agent.Prepare({EBlackboardKind::Agent, Input.first(FBlackboardAbi::DefaultKeyLimit)});
	bHasPassed &= TestTrue(TEXT("Agent and squad use distinct byte caps"),
		TooLarge.Error == EBlackboardLayoutError::StrideTooLarge
			&& TooLarge.Limit == FBlackboardAbi::DefaultAgentByteLimit
			&& Squad.Prepare({EBlackboardKind::Squad, Input.first(FBlackboardAbi::DefaultKeyLimit)}).Error
				   == EBlackboardLayoutError::None
			&& Squad.GetStride() == FBlackboardAbi::DefaultSquadByteLimit);

	constexpr std::size_t AgentKeys = FBlackboardAbi::DefaultAgentByteLimit / WordBytes;
	bHasPassed &= TestTrue(TEXT("Exactly full agent board is supported"),
		Agent.Prepare({EBlackboardKind::Agent, Input.first(AgentKeys)}).Error == EBlackboardLayoutError::None
			&& Agent.GetStride() == FBlackboardAbi::DefaultAgentByteLimit);

	constexpr std::array<FBlackboardKeyDefinition, 1> Simple{{{"Bit", EBlackboardValueType::Bool, true, Writer}}};
	FBlackboardLayout Small;
	const FBlackboardLayoutDiagnostic Padded = Small.Prepare({EBlackboardKind::Agent, Simple, {1, 15, 0}});
	bHasPassed &= TestTrue(TEXT("Configured cap applies to padded stride"),
		Padded.Error == EBlackboardLayoutError::StrideTooLarge && Padded.Limit == 15 && !Small.IsPrepared());

	FBlackboardLayout Range;
	const FBlackboardLayoutDiagnostic RangeError =
		Range.Prepare({EBlackboardKind::Squad, Input, {StrideKeys, 0, MaxStride + 1}});
	bHasPassed &= TestTrue(TEXT("Padding beyond the 16-bit stride range is rejected before narrowing"),
		RangeError.Error == EBlackboardLayoutError::StrideTooLarge && RangeError.Limit == MaxStride
			&& !Range.IsPrepared());
	return bHasPassed;
}
}

#endif
