#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <cstdint>
#include <span>
#include <tuple>
#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionPreparationDecodeTest, "NexusAI.ConditionVM.Preparation.Decode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionPreparationDecodeTest::RunTest(const FString&)
{
	using EError = EConditionPrepareError;
	using FCase = std::tuple<EError, FConditionByteOffset, std::vector<std::uint8_t>>;
	const std::array<FCase, 14> Cases{{
		{EError::UnknownOpcode, 0, {0x04, 0x7F}},
		{EError::UnknownOpcode, 0, {0xFF, 0x7F}},
		{EError::TruncatedImmediate, 0, {0x01}},
		{EError::TruncatedImmediate, 0, {0x10, 0x00}},
		{EError::TruncatedImmediate, 2, {0x01, 0x00, 0x02, 0x12, 0x34, 0xAB}},
		{EError::InvalidBoolLiteral, 0, {0x01, 0x02, 0x7F}},
		{EError::NonFiniteLiteral, 0, {0x03, 0x00, 0x00, 0x80, 0x7F, 0x7F}},
		{EError::NonFiniteLiteral, 0, {0x03, 0x01, 0x00, 0xC0, 0x7F, 0x7F}},
		{EError::NonTerminalReturn, 2, {0x01, 0x00, 0x7F, 0x31}},
		{EError::MissingReturn, 0, {0x01, 0x00}},
		{EError::InvalidBranchDisplacement, 0, {0x40, 0x00, 0x00, 0x7F}},
		{EError::InvalidBranchDisplacement, 0, {0x40, 0xFF, 0xFF, 0x7F}},
		{EError::BranchTargetOutsideProgram, 0, {0x40, 0x01, 0x00, 0x7F}},
		{EError::BranchTargetNotInstruction, 0, {0x40, 0x01, 0x00, 0x01, 0x00, 0x7F}},
	}};
	FConditionProgram Program;
	bool bHasPassed = TestTrue(TEXT("Empty program is rejected"), Program.Prepare({}).Error == EError::EmptyBytecode);
	FConditionProgramDefinition Invalid;
	Invalid.Version = FConditionAbi::Version + 1;
	const FConditionPrepareDiagnostic Version = Program.Prepare(Invalid);
	bHasPassed &= TestTrue(TEXT("Unknown ABI version reports supported version"),
		Version.Error == EError::UnsupportedVersion && Version.Operand == Invalid.Version
			&& Version.Limit == FConditionAbi::Version);
	Invalid.Version = FConditionAbi::Version;
	Invalid.ResultKind = static_cast<EConditionResultKind>(0xFF);
	bHasPassed &=
		TestTrue(TEXT("Invalid result kind is rejected"), Program.Prepare(Invalid).Error == EError::InvalidResultKind);

	for (const FCase& Case : Cases)
	{
		const std::vector<std::uint8_t>& Bytes = std::get<2>(Case);
		const FConditionByteOffset ExpectedOffset = std::get<1>(Case);
		const FConditionPrepareDiagnostic Diagnostic =
			Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Bytes})});
		bHasPassed &= TestTrue(
			FString::Printf(TEXT("Decode rejection %u at its byte offset"), static_cast<unsigned>(std::get<0>(Case))),
			Diagnostic.Error == std::get<0>(Case) && Diagnostic.Offset == ExpectedOffset
				&& Diagnostic.Opcode == static_cast<EConditionOpcode>(Bytes[ExpectedOffset]) && !Program.IsPrepared()
				&& Program.GetInstructionCount() == 0 && Program.GetMaxStackDepth() == 0);
	}

	constexpr std::array<std::uint8_t, 6> Finite{0x03, 0x01, 0x00, 0x00, 0x00, 0x7F};
	bHasPassed &= TestTrue(TEXT("A failed program can be retried with a finite subnormal float literal"),
		Program.Prepare({1, EConditionResultKind::Float32, std::as_bytes(std::span{Finite})}).Error == EError::None
			&& Program.GetInstructionCount() == 2 && Program.GetMaxStackDepth() == 1);
	return bHasPassed;
}
}

#endif
