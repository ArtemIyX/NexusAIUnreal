#include "ConditionBatchFixture.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchColumnsTest, "NexusAI.ConditionVM.Batch.Columns",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchColumnsChecks
{
public:
	[[nodiscard]] static bool CheckBoundsAndValidation();
	[[nodiscard]] static bool CheckRepeatedKey();
	[[nodiscard]] static bool CheckFloatFaultReplay();

private:
	static constexpr std::size_t LaneCount = 17;
	static constexpr std::size_t EnabledOffset = 12;
	static constexpr float FloatSentinel = 42.0F;

	template <typename T>
	[[nodiscard]] static bool CheckScalarParity(
		const FConditionProgram& Program, const FConditionBatchFixture& Fixture, T Seed);
};

bool FConditionBatchColumnsChecks::CheckBoundsAndValidation()
{
	FConditionBatchFixture Fixture;
	FConditionBatchFixture Other;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount)
		|| !Other.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount))
	{
		return false;
	}
	const FConditionProgram& Program = Fixture.GetProgram();
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts();
	std::size_t WordCount = 0;
	if (!Program.GetBatchColumnWordCount(LaneCount, WordCount) || WordCount == 0)
	{
		return false;
	}
	std::vector<std::uint32_t> Words(WordCount);
	std::array<FConditionBatchLane<bool>, LaneCount> Lanes{};
	Lanes.front() = {true, {EConditionEvalError::DivisionByZero}};
	FConditionBatchColumns Columns;
	const bool bRejectsSizeAndOwner =
		!Program.GetBatchColumnWordCount(std::numeric_limits<std::size_t>::max(), WordCount)
		&& !Program.PrepareBatchColumns(Contexts, std::span{Words}.first(Words.size() - 1), Columns)
		&& !Program.EvaluateBatchColumns(Columns, Lanes) && Program.PrepareBatchColumns(Contexts, Words, Columns)
		&& !Program.EvaluateBatchColumns(Columns, std::span{Lanes}.first(Lanes.size() - 1))
		&& !Other.GetProgram().EvaluateBatchColumns(Columns, Lanes) && Lanes.front().Value
		&& Lanes.front().Diagnostic.Error == EConditionEvalError::DivisionByZero;

	std::array<FConditionContext, LaneCount> ForeignContexts{};
	std::copy(Contexts.begin(), Contexts.end(), ForeignContexts.begin());
	ForeignContexts.back().Squad = Other.GetContexts().back().Squad;
	const bool bRejectsForeignLayout = !Program.PrepareBatchColumns(ForeignContexts, Words, Columns);
	Fixture.GetMutableAgentBytes()[1 + EnabledOffset] = std::byte{2};
	return bRejectsSizeAndOwner && bRejectsForeignLayout && !Program.PrepareBatchColumns(Contexts, Words, Columns)
		&& !Program.EvaluateBatchColumns(Columns, Lanes);
}

bool FConditionBatchColumnsChecks::CheckRepeatedKey()
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount))
	{
		return false;
	}
	constexpr std::array<std::uint8_t, 8> Bytecode{0x10, EnabledOffset, 0, 0x10, EnabledOffset, 0, 0x31, 0x7F};
	const FConditionLayoutBindings Layouts = Fixture.GetProgram().GetLayoutBindings();
	const FConditionProgramDefinition Definition{FConditionAbi::Version, EConditionResultKind::Bool,
		std::as_bytes(std::span{Bytecode}), Layouts.Agent->GetHash()};
	FConditionProgram Program;
	std::size_t WordCount = 0;
	return Program.Prepare(Definition, Layouts).Error == EConditionPrepareError::None
		&& Program.GetBatchColumnWordCount(LaneCount, WordCount) && WordCount == LaneCount
		&& CheckScalarParity(Program, Fixture, true) && CheckScalarParity(Fixture.GetProgram(), Fixture, false);
}

bool FConditionBatchColumnsChecks::CheckFloatFaultReplay()
{
	FConditionBatchFixture Fixture;
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardFloat, LaneCount))
	{
		return false;
	}

	constexpr std::size_t FactorOffset = 4;
	constexpr std::size_t FaultLane = 7;
	const FConditionProgram& Program = Fixture.GetProgram();
	const std::size_t SquadStride = Program.GetLayoutBindings().Squad->GetStride();
	std::span<std::byte> Bytes = Fixture.GetMutableSquadBytes();
	std::fill_n(Bytes.begin() + 1 + FaultLane * SquadStride + FactorOffset, sizeof(float), std::byte{0});
	float Value = FloatSentinel;
	return Program.Evaluate(Fixture.GetContexts()[FaultLane], Value).Error == EConditionEvalError::DivisionByZero
		&& Value == FloatSentinel && CheckScalarParity(Program, Fixture, FloatSentinel);
}

template <typename T>
bool FConditionBatchColumnsChecks::CheckScalarParity(
	const FConditionProgram& Program, const FConditionBatchFixture& Fixture, const T Seed)
{
	std::size_t WordCount = 0;
	if (!Program.GetBatchColumnWordCount(LaneCount, WordCount))
	{
		return false;
	}
	std::vector<std::uint32_t> Storage(WordCount + 1);
	FConditionBatchColumns Columns;
	std::array<FConditionBatchLane<T>, LaneCount> Lanes{};
	for (FConditionBatchLane<T>& Lane : Lanes)
	{
		Lane.Value = Seed;
	}
	if (!Program.PrepareBatchColumns(Fixture.GetContexts(), std::span{Storage}.subspan(1), Columns)
		|| !Program.EvaluateBatchColumns(Columns, Lanes))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Lanes.size(); ++Index)
	{
		T Expected = Seed;
		const FConditionEvalDiagnostic Diagnostic = Program.Evaluate(Fixture.GetContexts()[Index], Expected);
		const FConditionBatchLane<T>& Actual = Lanes[Index];
		if (Diagnostic.Error != Actual.Diagnostic.Error || Diagnostic.Offset != Actual.Diagnostic.Offset
			|| Diagnostic.Opcode != Actual.Diagnostic.Opcode
			|| Diagnostic.BlackboardError != Actual.Diagnostic.BlackboardError)
		{
			return false;
		}
		if constexpr (std::is_same_v<T, float>)
		{
			if (std::bit_cast<std::uint32_t>(Expected) != std::bit_cast<std::uint32_t>(Actual.Value))
			{
				return false;
			}
		}
		else if (Actual.Value != Expected)
		{
			return false;
		}
	}
	return true;
}

bool FConditionBatchColumnsTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("Column staging validates storage, layout, values and cache ownership"),
		FConditionBatchColumnsChecks::CheckBoundsAndValidation());
	TestTrue(TEXT("Repeated typed keys share a column and match scalar values"),
		FConditionBatchColumnsChecks::CheckRepeatedKey());
	TestTrue(TEXT("Staged float faults retain scalar values and diagnostics"),
		FConditionBatchColumnsChecks::CheckFloatFaultReplay());
	return !HasAnyErrors();
}
}
#endif
