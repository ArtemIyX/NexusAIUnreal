#include "ConditionTestBytecode.h"
#include "ConditionVM/ConditionProgram.h"

#include "Misc/AutomationTest.h"

#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <tuple>

#if WITH_DEV_AUTOMATION_TESTS

namespace Nexus::ConditionVM::Tests
{
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConditionEvaluationNumericTest, "NexusAI.ConditionVM.Evaluation.Numeric",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FConditionEvaluationNumericTest::RunTest(const FString&)
{
	using EOp = EConditionOpcode;
	using EError = EConditionEvalError;
	using FLimits = std::numeric_limits<float>;
	using FBinary = std::tuple<EOp, float, float, float>;
	constexpr float Subnormal = std::bit_cast<float>(std::uint32_t{1});
	constexpr float TwoSubnormals = std::bit_cast<float>(std::uint32_t{2});
	constexpr std::array<FBinary, 11> Binary{{
		{EOp::Add, 3.0F, 2.0F, 5.0F},
		{EOp::Subtract, 3.0F, 2.0F, 1.0F},
		{EOp::Multiply, -3.0F, 2.0F, -6.0F},
		{EOp::Divide, 3.0F, 2.0F, 1.5F},
		{EOp::Min, 2.0F, 3.0F, 2.0F},
		{EOp::Max, 2.0F, 3.0F, 3.0F},
		{EOp::Min, -0.0F, 0.0F, -0.0F},
		{EOp::Min, 0.0F, -0.0F, 0.0F},
		{EOp::Max, -0.0F, 0.0F, -0.0F},
		{EOp::Max, 0.0F, -0.0F, 0.0F},
		{EOp::Add, Subnormal, Subnormal, TwoSubnormals},
	}};
	bool bHasPassed = true;
	for (const FBinary& Case : Binary)
	{
		const EOp Opcode = std::get<0>(Case);
		FConditionTestBytecode Bytes;
		Bytes.Push(std::get<1>(Case));
		Bytes.Push(std::get<2>(Case));
		Bytes.Append(Opcode);
		Bytes.Append(EOp::Return);
		FConditionProgram Program;
		float Result = 9.0F;
		bHasPassed &= TestTrue(
			FString::Printf(TEXT("Binary float opcode %u returns its expected bits"), static_cast<unsigned>(Opcode)),
			Program.Prepare({1, EConditionResultKind::Float32, Bytes.GetBytes()}).Error == EConditionPrepareError::None
				&& Program.Evaluate({}, Result).Error == EError::None
				&& std::bit_cast<std::uint32_t>(Result) == std::bit_cast<std::uint32_t>(std::get<3>(Case)));
	}

	using FUnary = std::tuple<EOp, float, float>;
	constexpr float NegativeSubnormal = std::bit_cast<float>(std::uint32_t{0x80000001});
	constexpr std::array<FUnary, 6> Unary{{
		{EOp::Abs, -0.0F, 0.0F},
		{EOp::Abs, NegativeSubnormal, Subnormal},
		{EOp::Clamp01, -0.0F, 0.0F},
		{EOp::Clamp01, -5.0F, 0.0F},
		{EOp::Clamp01, 0.25F, 0.25F},
		{EOp::Clamp01, 5.0F, 1.0F},
	}};
	for (const FUnary& Case : Unary)
	{
		const EOp Opcode = std::get<0>(Case);
		FConditionTestBytecode Bytes;
		Bytes.Push(std::get<1>(Case));
		Bytes.Append(Opcode);
		Bytes.Append(EOp::Return);
		FConditionProgram Program;
		float Result = 9.0F;
		bHasPassed &= TestTrue(TEXT("Unary float operations preserve subnormals and canonicalize lower-bound zero"),
			Program.Prepare({1, EConditionResultKind::Float32, Bytes.GetBytes()}).Error == EConditionPrepareError::None
				&& Program.Evaluate({}, Result).Error == EError::None
				&& std::bit_cast<std::uint32_t>(Result) == std::bit_cast<std::uint32_t>(std::get<2>(Case)));
	}

	using FBad = std::tuple<EOp, float, float, EError>;
	constexpr std::array<FBad, 4> Failures{{
		{EOp::Divide, 1.0F, 0.0F, EError::DivisionByZero},
		{EOp::Divide, 1.0F, -0.0F, EError::DivisionByZero},
		{EOp::Add, FLimits::max(), FLimits::max(), EError::NonFiniteResult},
		{EOp::Multiply, FLimits::lowest(), 2.0F, EError::NonFiniteResult},
	}};
	for (const FBad& Case : Failures)
	{
		const EOp Opcode = std::get<0>(Case);
		FConditionTestBytecode Bytes;
		Bytes.Push(std::get<1>(Case));
		Bytes.Push(std::get<2>(Case));
		Bytes.Append(Opcode);
		Bytes.Append(EOp::Return);
		FConditionProgram Program;
		if (!TestTrue(TEXT("Prepare a program that fails at numeric evaluation"),
				Program.Prepare({1, EConditionResultKind::Float32, Bytes.GetBytes()}).Error
					== EConditionPrepareError::None))
		{
			return false;
		}
		float Result = 9.0F;
		const FConditionEvalDiagnostic Bad = Program.Evaluate({}, Result);
		bHasPassed &= TestTrue(TEXT("Numeric error reports the operation and preserves the caller result"),
			Bad.Error == std::get<3>(Case) && Bad.Offset == 10 && Bad.Opcode == Opcode && Result == 9.0F);
	}

	FConditionTestBytecode SignedZeroEquality;
	SignedZeroEquality.Push(0.0F);
	SignedZeroEquality.Push(-0.0F);
	SignedZeroEquality.Append(EOp::CompareEqual);
	SignedZeroEquality.Append(EOp::Return);
	FConditionProgram Equality;
	bool bIsEqual = false;
	bHasPassed &= TestTrue(TEXT("Float comparison considers both signed zeros equal"),
		Equality.Prepare({1, EConditionResultKind::Bool, SignedZeroEquality.GetBytes()}).Error
				== EConditionPrepareError::None
			&& Equality.Evaluate({}, bIsEqual).Error == EError::None && bIsEqual);

	FConditionTestBytecode Rounded;
	constexpr float PrecisionEdge = 16777216.0F;
	Rounded.Push(PrecisionEdge);
	Rounded.Push(1.0F);
	Rounded.Append(EOp::Add);
	Rounded.Push(PrecisionEdge);
	Rounded.Append(EOp::Subtract);
	Rounded.Append(EOp::Return);
	FConditionProgram Rounding;
	float RoundedValue = 9.0F;
	bHasPassed &= TestTrue(TEXT("Intermediate addition rounds to binary32 with nearest-even ties"),
		Rounding.Prepare({1, EConditionResultKind::Float32, Rounded.GetBytes()}).Error == EConditionPrepareError::None
			&& Rounding.Evaluate({}, RoundedValue).Error == EError::None && RoundedValue == 0.0F);

	FConditionTestBytecode Unfused;
	Unfused.Push(std::bit_cast<float>(std::uint32_t{0x3F800001}));
	Unfused.Push(std::bit_cast<float>(std::uint32_t{0x3F7FFFFE}));
	Unfused.Append(EOp::Multiply);
	Unfused.Push(1.0F);
	Unfused.Append(EOp::Subtract);
	Unfused.Append(EOp::Return);
	FConditionProgram NoFusion;
	RoundedValue = 9.0F;
	bHasPassed &= TestTrue(TEXT("Adjacent multiply and subtract retain the intermediate binary32 rounding"),
		NoFusion.Prepare({1, EConditionResultKind::Float32, Unfused.GetBytes()}).Error == EConditionPrepareError::None
			&& NoFusion.Evaluate({}, RoundedValue).Error == EError::None && RoundedValue == 0.0F);
	return bHasPassed;
}
}

#endif
