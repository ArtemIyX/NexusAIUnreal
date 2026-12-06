#include "ConditionBatchFixture.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#if WITH_DEV_AUTOMATION_TESTS
namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionBatchTailTest, "NexusAI.ConditionVM.Batch.Tail",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

class FConditionBatchTailChecks
{
public:
	static constexpr std::size_t TailWidth = 4;
	static constexpr std::size_t PacketWidth = 8;
	static constexpr std::size_t MaxCount = PacketWidth + TailWidth + 3;
	static constexpr float Seed = -13.5F;

	[[nodiscard]] static bool Check(const FConditionProgram& Program, const std::span<const FConditionContext> Contexts)
	{
		std::array<FConditionBatchLane<float>, MaxCount + 1> Lanes;
		for (FConditionBatchLane<float>& Lane : Lanes)
		{
			Lane = {Seed, {EConditionEvalError::ResultKindMismatch, FConditionAbi::InvalidByteOffset}};
		}
		if (!Program.EvaluateBatch(Contexts, std::span{Lanes}))
		{
			return false;
		}
		for (std::size_t Lane = 0; Lane < Contexts.size(); ++Lane)
		{
			float Expected = Seed;
			const FConditionEvalDiagnostic ExpectedDiagnostic = Program.Evaluate(Contexts[Lane], Expected);
			const FConditionEvalDiagnostic& ActualDiagnostic = Lanes[Lane].Diagnostic;
			if (ExpectedDiagnostic.Error != ActualDiagnostic.Error
				|| ExpectedDiagnostic.Offset != ActualDiagnostic.Offset
				|| ExpectedDiagnostic.Opcode != ActualDiagnostic.Opcode
				|| ExpectedDiagnostic.BlackboardError != ActualDiagnostic.BlackboardError
				|| std::bit_cast<std::uint32_t>(Lanes[Lane].Value) != std::bit_cast<std::uint32_t>(Expected))
			{
				return false;
			}
		}
		return Lanes[Contexts.size()].Diagnostic.Error == EConditionEvalError::ResultKindMismatch
			&& Lanes[Contexts.size()].Value == Seed;
	}
};

bool FConditionBatchTailTest::RunTest(const FString&)
{
	using FChecks = FConditionBatchTailChecks;
	FConditionBatchFixture Fixture;
	if (!TestTrue(TEXT("Prepare float fixture"),
			Fixture.Prepare(EConditionBatchWorkload::BlackboardFloat, FChecks::MaxCount)))
	{
		return false;
	}

	const FConditionProgram& Program = Fixture.GetProgram();
	const std::span<const FConditionContext> Contexts = Fixture.GetContexts();
	const FConditionProgram Unprepared;
	TestTrue(TEXT("A complete four-lane packet cannot vectorize an unprepared program"),
		!Unprepared.CanUseBatchSimd() && FChecks::Check(Unprepared, Contexts.first(FChecks::TailWidth)));
	constexpr std::array<std::size_t, 6> Counts{FChecks::TailWidth - 1, FChecks::TailWidth, FChecks::PacketWidth - 1,
		FChecks::PacketWidth + FChecks::TailWidth - 1, FChecks::PacketWidth + FChecks::TailWidth, FChecks::MaxCount};
	for (const std::size_t Count : Counts)
	{
		TestTrue(TEXT("Tail values, diagnostics and the first inactive output match the scalar contract"),
			FChecks::Check(Program, Contexts.first(Count)));
	}

	constexpr std::size_t FaultLane = FChecks::PacketWidth + FChecks::TailWidth - 1;
	constexpr std::size_t FactorOffset = 4;
	const std::size_t SquadStride = Program.GetLayoutBindings().Squad->GetStride();
	const std::span<std::byte> SquadBytes = Fixture.GetMutableSquadBytes();
	constexpr float NegativeZero = -0.0F;
	std::memcpy(SquadBytes.data() + 1 + FaultLane * SquadStride + FactorOffset, &NegativeZero, sizeof(NegativeZero));
	TestTrue(TEXT("A divide-by-zero in the fourth tail lane restores scalar diagnostics and seeded output"),
		FChecks::Check(Program, Contexts));
	return true;
}
}
#endif
