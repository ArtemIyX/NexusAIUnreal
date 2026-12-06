#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <variant>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionTraceBoundsTest, "NexusAI.ConditionVM.Trace.Bounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionTraceBoundsTest::RunTest(const FString&)
{
	using EError = EConditionEvalError;
	constexpr std::array<std::uint8_t, 12> Code{
		0x03,
		0,
		0,
		0x80,
		0x3F,
		0x03,
		0,
		0,
		0,
		0x80,
		0x2B,
		0x7F,
	};
	constexpr std::array<std::uint8_t, 6> SuccessCode{0x03, 0, 0, 0xC0, 0x3F, 0x7F};
	FConditionProgram Division;
	FConditionProgram Success;
	if (!TestTrue(TEXT("Prepare bounded explain fixtures"),
			Division.Prepare({1, EConditionResultKind::Float32, std::as_bytes(std::span{Code})}).Error
					== EConditionPrepareError::None
				&& Success.Prepare({1, EConditionResultKind::Float32, std::as_bytes(std::span{SuccessCode})}).Error
					   == EConditionPrepareError::None))
	{
		return false;
	}

	constexpr FConditionByteOffset Marker = 999;
	const FConditionTraceEntry Sentinel{Marker, EConditionOpcode::PushInt32, Marker, std::int32_t{-1}};
	constexpr std::size_t Executed = 3;
	constexpr std::array<std::size_t, 4> Capacities{0, 1, Executed, 6};
	float OrdinaryOutput = 7.0F;
	const FConditionEvalDiagnostic Ordinary = Division.Evaluate({}, OrdinaryOutput);
	bool bHasPassed = TestTrue(TEXT("Normal failure preserves result"),
		Ordinary.Error == EError::DivisionByZero && Ordinary.Offset == 10 && OrdinaryOutput == 7.0F);
	std::array<FConditionTraceEntry, 6> Entries{};
	for (const std::size_t Capacity : Capacities)
	{
		Entries.fill(Sentinel);
		float Value = 7.0F;
		const FConditionTraceResult Trace = Division.EvaluateTraced({}, Value, std::span{Entries}.first(Capacity));
		const std::size_t Written = std::min(Capacity, Executed);
		bHasPassed &= TestTrue(
			TEXT("Tracing retains the same failure and reports bounded writes including the failed instruction"),
			Trace.Diagnostic.Error == Ordinary.Error && Trace.Diagnostic.Offset == Ordinary.Offset
				&& Trace.Diagnostic.Opcode == Ordinary.Opcode
				&& Trace.Diagnostic.BlackboardError == Ordinary.BlackboardError && Value == 7.0F
				&& Trace.Executed == Executed && Trace.Written == Written
				&& Trace.bIsTruncated == (Written < Executed));
		for (std::size_t Index = Written; Index < Entries.size(); ++Index)
		{
			bHasPassed &= TestTrue(TEXT("Slots beyond the written prefix retain their sentinels"),
				Entries[Index].Offset == Marker && Entries[Index].Value == Sentinel.Value);
		}
		if (Written != 0)
		{
			bHasPassed &= TestTrue(TEXT("Valid executed prefix precedes the failed operation"),
				Entries[0].Offset == 0 && Entries[0].Opcode == EConditionOpcode::PushFloat32
					&& Entries[0].Value == FConditionValue{1.0F} && Entries[0].Error == EError::None);
		}
		if (Written == Executed)
		{
			bHasPassed &= TestTrue(TEXT("Failure entry carries the precise opcode and no value"),
				Entries[2].Offset == Ordinary.Offset && Entries[2].Opcode == EConditionOpcode::Divide
					&& Entries[2].Error == EError::DivisionByZero
					&& std::holds_alternative<std::monostate>(Entries[2].Value));
		}
	}

	Entries.fill(Sentinel);
	bool bIsWrongOutput = true;
	const FConditionTraceResult Bad = Success.EvaluateTraced({}, bIsWrongOutput, Entries);
	bHasPassed &= TestTrue(TEXT("Result-kind preflight neither executes nor touches trace or result storage"),
		Bad.Diagnostic.Error == EError::ResultKindMismatch && Bad.Diagnostic.Offset == FConditionAbi::InvalidByteOffset
			&& bIsWrongOutput && Bad.Written == 0 && Bad.Executed == 0 && !Bad.bIsTruncated
			&& Entries.front().Offset == Marker && Entries.back().Offset == Marker);

	float Result = 0.0F;
	const FConditionTraceResult Good = Success.EvaluateTraced({}, Result, Entries);
	bHasPassed &= TestTrue(TEXT("Float trace shows the typed return in an oversized span"),
		Good.Diagnostic.Error == EError::None && Good.Written == 2 && Good.Executed == 2 && !Good.bIsTruncated
			&& Result == 1.5F && Entries[1].Opcode == EConditionOpcode::Return
			&& Entries[1].Value == FConditionValue{1.5F} && Entries[2].Offset == Marker
			&& Entries.back().Offset == Marker);
	Result = 0.0F;
	const FConditionTraceResult Empty = Success.EvaluateTraced({}, Result, {});
	bHasPassed &= TestTrue(TEXT("Zero-capacity trace reports execution and still publishes the same result"),
		Empty.Diagnostic.Error == EError::None && Empty.Written == 0 && Empty.Executed == 2 && Empty.bIsTruncated
			&& Result == 1.5F);
	return bHasPassed;
}
}

#endif
