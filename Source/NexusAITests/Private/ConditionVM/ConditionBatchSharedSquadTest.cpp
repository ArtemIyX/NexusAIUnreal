#include "ConditionBatchFixture.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <type_traits>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchSharedSquadTest, "NexusAI.ConditionVM.Batch.SharedSquad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchSharedSquadChecks
{
public:
	[[nodiscard]] static bool CheckBool();
	[[nodiscard]] static bool CheckFloat();

private:
	static constexpr std::size_t PacketWidth = 8;
	static constexpr std::size_t LaneCount = PacketWidth * 2 + 1;
	static constexpr std::size_t MixedLane = PacketWidth + 4;
	static constexpr std::uint8_t ReadyOffset = 8;
	static constexpr std::size_t SharedSource = 1;

	[[nodiscard]] static bool PrepareSquadLoad(const FConditionBatchFixture& Fixture,
		std::span<const std::uint8_t> Code, EConditionResultKind Kind, FConditionProgram& OutProgram);

	[[nodiscard]] static std::array<FConditionContext, LaneCount> MakeContexts(const FConditionBatchFixture& Fixture);

	template <typename T>
	[[nodiscard]] static bool CheckScalarParity(
		const FConditionProgram& Program, std::span<const FConditionContext> Contexts, T Seed);
};

bool FConditionBatchSharedSquadChecks::PrepareSquadLoad(const FConditionBatchFixture& Fixture,
	const std::span<const std::uint8_t> Code, const EConditionResultKind Kind, FConditionProgram& OutProgram)
{
	const FConditionLayoutBindings Layouts = Fixture.GetProgram().GetLayoutBindings();
	const FConditionProgramDefinition Definition{
		FConditionAbi::Version, Kind, std::as_bytes(Code), {}, Layouts.Squad->GetHash()};
	return OutProgram.Prepare(Definition, Layouts).Error == EConditionPrepareError::None;
}

std::array<FConditionContext, FConditionBatchSharedSquadChecks::LaneCount>
FConditionBatchSharedSquadChecks::MakeContexts(const FConditionBatchFixture& Fixture)
{
	std::array<FConditionContext, LaneCount> Contexts{};
	for (FConditionContext& Context : Contexts)
	{
		Context.Squad = Fixture.GetContexts()[SharedSource].Squad;
	}
	Contexts[MixedLane].Squad = Fixture.GetContexts().front().Squad;
	Contexts.back().Squad = Fixture.GetContexts().back().Squad;
	return Contexts;
}

bool FConditionBatchSharedSquadChecks::CheckBool()
{
	FConditionBatchFixture Fixture;
	FConditionProgram Program;
	constexpr std::array<std::uint8_t, 4> Bytecode{0x13, ReadyOffset, 0, 0x7F};
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardBool, LaneCount)
		|| !PrepareSquadLoad(Fixture, Bytecode, EConditionResultKind::Bool, Program))
	{
		return false;
	}

	const std::array<FConditionContext, LaneCount> Contexts = MakeContexts(Fixture);
	bool MixedValue = true;
	bool SharedValue = false;
	if (Program.Evaluate(Contexts[MixedLane], MixedValue).Error != EConditionEvalError::None || MixedValue
		|| Program.Evaluate(Contexts.front(), SharedValue).Error != EConditionEvalError::None || !SharedValue
		|| !CheckScalarParity(Program, std::span{Contexts}.first<PacketWidth>(), false)
		|| !CheckScalarParity(Program, Contexts, false))
	{
		return false;
	}

	const std::size_t Stride = Program.GetLayoutBindings().Squad->GetStride();
	Fixture.GetMutableSquadBytes()[1 + SharedSource * Stride + ReadyOffset] = std::byte{2};
	return Program.Evaluate(Contexts.front(), SharedValue).BlackboardError
			== Blackboard::EBlackboardAccessError::InvalidValue
		&& CheckScalarParity(Program, std::span{Contexts}.first<PacketWidth>(), true)
		&& CheckScalarParity(Program, Contexts, true);
}

bool FConditionBatchSharedSquadChecks::CheckFloat()
{
	FConditionBatchFixture Fixture;
	FConditionProgram Program;
	constexpr std::array<std::uint8_t, 4> Bytecode{0x15, 0, 0, 0x7F};
	if (!Fixture.Prepare(EConditionBatchWorkload::BlackboardFloat, LaneCount)
		|| !PrepareSquadLoad(Fixture, Bytecode, EConditionResultKind::Float32, Program))
	{
		return false;
	}

	constexpr float Sentinel = 42.0F;
	std::array<FConditionContext, LaneCount> Contexts = MakeContexts(Fixture);
	if (!CheckScalarParity(Program, std::span{Contexts}.first<PacketWidth>(), Sentinel)
		|| !CheckScalarParity(Program, Contexts, Sentinel))
	{
		return false;
	}

	FConditionBatchFixture Other;
	if (!Other.Prepare(EConditionBatchWorkload::BlackboardFloat, LaneCount))
	{
		return false;
	}
	Contexts[MixedLane].Squad = Other.GetContexts()[SharedSource].Squad;
	return CheckScalarParity(Program, Contexts, Sentinel);
}

template <typename T>
bool FConditionBatchSharedSquadChecks::CheckScalarParity(
	const FConditionProgram& Program, const std::span<const FConditionContext> Contexts, const T Seed)
{
	std::array<FConditionBatchLane<T>, LaneCount> Lanes{};
	for (FConditionBatchLane<T>& Lane : Lanes)
	{
		Lane.Value = Seed;
	}
	if (!Program.EvaluateBatch(Contexts, Lanes))
	{
		return false;
	}
	for (std::size_t Index = 0; Index < Contexts.size(); ++Index)
	{
		T Expected = Seed;
		const FConditionEvalDiagnostic Diagnostic = Program.Evaluate(Contexts[Index], Expected);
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

bool FConditionBatchSharedSquadTest::RunTest(const FString& Parameters)
{
	(void)Parameters;
	TestTrue(TEXT("Shared and mixed Squad Bool lanes preserve values and malformed-slot diagnostics"),
		FConditionBatchSharedSquadChecks::CheckBool());
	TestTrue(TEXT("Shared and mixed Squad Float32 lanes preserve values and foreign-layout diagnostics"),
		FConditionBatchSharedSquadChecks::CheckFloat());
	return !HasAnyErrors();
}
}
#endif
