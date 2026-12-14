#include "Blackboard/BlackboardBoard.h"
#include "Blackboard/BlackboardLayout.h"
#include "ConditionVM/ConditionProgram.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace Nexus::ConditionVM::Tests
{
class FConditionReferenceTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EOp = EConditionOpcode;
	using EPrep = EConditionPrepareError;
	using EEval = EConditionEvalError;
	using FBytes = std::vector<std::uint8_t>;
	static constexpr unsigned Seed = 0xC06AB1;
	static constexpr std::size_t Cases = 512;
	static constexpr std::uint8_t FloatBodyBytes = 20;
	static constexpr float Sentinel = 99.0F;

	[[nodiscard]] static bool CheckGolden();
	[[nodiscard]] static bool CheckMalformed();
	[[nodiscard]] static bool CheckLimits();
	[[nodiscard]] static bool CheckGeneratedBool(std::mt19937& Random);
	[[nodiscard]] static bool CheckGeneratedFloat(std::mt19937& Random);
	[[nodiscard]] static bool Compare(EOp Opcode, std::int32_t Left, std::int32_t Right);
	[[nodiscard]] static float Compute(EOp Opcode, float Left, float Right);
	[[nodiscard]] static float MakeFloat(std::mt19937& Random);
	[[nodiscard]] static bool Reject(std::span<const std::uint8_t> Code, EPrep Error);
	static void AppendWord(FBytes& Code, EOp Opcode, std::uint32_t Bits);
};

bool FConditionReferenceTest::CheckGolden()
{
	using namespace Blackboard;
	constexpr FBlackboardWriterId Producer = 1;
	constexpr FBlackboardLayoutHash GoldenHash = 0x2B7D7B7C;
	constexpr std::array<FBlackboardKeyDefinition, 3> Keys{{
		{"HasThreat", EBlackboardValueType::Bool, false, Producer},
		{"ThreatDistance", EBlackboardValueType::Float32, 0.0F, Producer},
		{"Ammo", EBlackboardValueType::Int32, std::int32_t{30}, Producer},
	}};
	constexpr std::array<std::uint8_t, 21> Code{0x10, 0x08, 0x00, 0x41, 0x0C, 0x00, 0x12, 0x04, 0x00, 0x03, 0x00, 0x00,
		0x20, 0x41, 0x20, 0x40, 0x02, 0x00, 0x01, 0x00, 0x7F};
	constexpr EBlackboardAccessError Ok = EBlackboardAccessError::None;
	FBlackboardLayout Layout;
	FBlackboardLayout Foreign;
	FBlackboardBoard Board;
	FBlackboardBoard Other;
	std::array<std::byte, FBlackboardAbi::StrideAlignment> Bytes{};
	std::array<std::byte, FBlackboardAbi::StrideAlignment> OtherBytes{};
	TBlackboardKey<bool> Threat;
	TBlackboardKey<float> Distance;
	FConditionProgram Program;
	if (Layout.Prepare({EBlackboardKind::Agent, Keys}).Error != EBlackboardLayoutError::None
		|| Foreign.Prepare({EBlackboardKind::Agent, Keys}).Error != EBlackboardLayoutError::None
		|| Layout.GetHash() != GoldenHash || Foreign.GetHash() != GoldenHash || Board.Initialize(Layout, Bytes) != Ok
		|| Other.Initialize(Foreign, OtherBytes) != Ok || Layout.Resolve("HasThreat", Threat) != Ok
		|| Layout.Resolve("ThreatDistance", Distance) != Ok
		|| Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Code}), GoldenHash}, {&Layout}).Error
			   != EPrep::None)
	{
		return false;
	}
	bool bIsResult = true;
	const FConditionContext Context{Board.GetView(), {}};
	if (Program.Evaluate({}, bIsResult).Error != EEval::MissingAgentView || !bIsResult
		|| Program.Evaluate({Other.GetView(), {}}, bIsResult).Error != EEval::AgentLayoutMismatch || !bIsResult
		|| Program.Evaluate(Context, bIsResult).Error != EEval::None || bIsResult
		|| Board.Write(Threat, Producer, true) != Ok || Board.Write(Distance, Producer, 5.0F) != Ok)
	{
		return false;
	}
	const std::array<std::byte, FBlackboardAbi::StrideAlignment> Published = Bytes;
	std::array<FConditionTraceEntry, 8> Entries{};
	const FConditionTraceResult Trace = Program.EvaluateTraced(Context, bIsResult, Entries);
	return Trace.Diagnostic.Error == EEval::None && bIsResult && Trace.Executed == 7 && Trace.Written == 7
		&& Entries[1].NextOffset == 6 && Entries[5].NextOffset == 20 && Entries[6].Opcode == EOp::Return
		&& Bytes == Published;
}

bool FConditionReferenceTest::Reject(const std::span<const std::uint8_t> Code, const EPrep Error)
{
	FConditionProgram Program;
	return Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(Code)}).Error == Error && !Program.IsPrepared()
		&& Program.GetInstructionCount() == 0;
}

bool FConditionReferenceTest::CheckMalformed()
{
	constexpr std::array<std::uint8_t, 12> Mixed{0x02, 0, 0, 0, 0, 0x03, 0, 0, 0, 0, 0x24, 0x7F};
	constexpr std::array<std::uint8_t, 6> Branch{0x40, 0x01, 0, 0x01, 0x00, 0x7F};
	constexpr std::array<std::uint8_t, 10> Join{0x01, 0x01, 0x41, 0x04, 0, 0x01, 0, 0x01, 0x01, 0x7F};
	return Reject(Mixed, EPrep::StackTypeMismatch) && Reject(Branch, EPrep::BranchTargetNotInstruction)
		&& Reject(Join, EPrep::StackJoinMismatch);
}

bool FConditionReferenceTest::CheckLimits()
{
	constexpr std::uint8_t Push = static_cast<std::uint8_t>(EOp::PushBool);
	constexpr std::uint8_t And = static_cast<std::uint8_t>(EOp::And);
	constexpr std::uint8_t Not = static_cast<std::uint8_t>(EOp::Not);
	constexpr std::uint8_t Ret = static_cast<std::uint8_t>(EOp::Return);
	constexpr std::size_t Fill = FConditionAbi::MaxInstructions - 2 * FConditionAbi::MaxStackSlots;
	FBytes Code;
	for (std::size_t Index = 0; Index < FConditionAbi::MaxStackSlots; ++Index)
	{
		Code.insert(Code.end(), {Push, 1});
	}
	Code.insert(Code.end(), FConditionAbi::MaxStackSlots - 1, And);
	Code.insert(Code.end(), Fill, Not);
	Code.push_back(Ret);
	FConditionProgram Program;
	bool bIsResult = false;
	std::array<FConditionTraceEntry, FConditionAbi::MaxInstructions> Entries{};
	if (Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Code})}).Error != EPrep::None
		|| Program.GetInstructionCount() != FConditionAbi::MaxInstructions
		|| Program.GetMaxStackDepth() != FConditionAbi::MaxStackSlots)
	{
		return false;
	}
	const FConditionTraceResult Trace = Program.EvaluateTraced({}, bIsResult, Entries);
	Code.insert(Code.end() - 1, Not);
	if (Trace.Diagnostic.Error != EEval::None || !bIsResult || Trace.Executed != FConditionAbi::MaxInstructions
		|| Trace.Written != Trace.Executed || Trace.bIsTruncated || !Reject(Code, EPrep::InstructionLimitExceeded))
	{
		return false;
	}

	Code.erase(Code.end() - (Fill + 2), Code.end());
	Code.insert(Code.begin(), {Push, 1});
	Code.insert(Code.end(), {And, Ret});
	return Reject(Code, EPrep::StackOverflow);
}

void FConditionReferenceTest::AppendWord(FBytes& Code, const EOp Opcode, const std::uint32_t Bits)
{
	constexpr unsigned ByteBits = 8;
	Code.push_back(static_cast<std::uint8_t>(Opcode));
	for (unsigned Index = 0; Index < sizeof(Bits); ++Index)
	{
		Code.push_back(static_cast<std::uint8_t>(Bits >> (Index * ByteBits)));
	}
}

bool FConditionReferenceTest::Compare(const EOp Opcode, const std::int32_t Left, const std::int32_t Right)
{
	switch (Opcode)
	{
		case EOp::CompareLess:
			return Left < Right;
		case EOp::CompareLessEqual:
			return Left <= Right;
		case EOp::CompareGreater:
			return Left > Right;
		case EOp::CompareGreaterEqual:
			return Left >= Right;
		case EOp::CompareEqual:
			return Left == Right;
		case EOp::CompareNotEqual:
			return Left != Right;
		default:
			std::abort();
	}
}

float FConditionReferenceTest::Compute(const EOp Opcode, const float Left, const float Right)
{
	switch (Opcode)
	{
		case EOp::Add:
			return Left + Right;
		case EOp::Subtract:
			return Left - Right;
		case EOp::Multiply:
			return Left * Right;
		case EOp::Divide:
			return Left / Right;
		case EOp::Min:
			return Right < Left ? Right : Left;
		case EOp::Max:
			return Left < Right ? Right : Left;
		default:
			std::abort();
	}
}

float FConditionReferenceTest::MakeFloat(std::mt19937& Random)
{
	constexpr std::int32_t Width = 51;
	return static_cast<float>(static_cast<std::int32_t>(Random() % Width) - Width / 2) * 0.25F;
}

bool FConditionReferenceTest::CheckGeneratedBool(std::mt19937& Random)
{
	constexpr std::array Comparisons{EOp::CompareLess, EOp::CompareLessEqual, EOp::CompareGreater,
		EOp::CompareGreaterEqual, EOp::CompareEqual, EOp::CompareNotEqual};
	const std::int32_t Left = std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(Random()));
	const std::int32_t Right =
		Random() % 2 == 0 ? Left : std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(Random()));
	const EOp Comparison = Comparisons[Random() % Comparisons.size()];
	const float Numerator = MakeFloat(Random);
	const float Divisor = Random() % 2 == 0 ? 0.0F : 2.0F;
	const float Threshold = MakeFloat(Random);

	FBytes Code;
	AppendWord(Code, EOp::PushInt32, std::bit_cast<std::uint32_t>(Left));
	AppendWord(Code, EOp::PushInt32, std::bit_cast<std::uint32_t>(Right));
	Code.insert(Code.end(), {static_cast<std::uint8_t>(Comparison), 0x41, FloatBodyBytes, 0});
	AppendWord(Code, EOp::PushFloat32, std::bit_cast<std::uint32_t>(Numerator));
	AppendWord(Code, EOp::PushFloat32, std::bit_cast<std::uint32_t>(Divisor));
	Code.push_back(static_cast<std::uint8_t>(EOp::Divide));
	AppendWord(Code, EOp::PushFloat32, std::bit_cast<std::uint32_t>(Threshold));
	Code.insert(Code.end(), {0x20, 0x40, 0x02, 0, 0x01, 0, 0x7F});

	FConditionProgram Program;
	if (Program.Prepare({1, EConditionResultKind::Bool, std::as_bytes(std::span{Code})}).Error != EPrep::None)
	{
		return false;
	}
	const bool bIsGuarded = Compare(Comparison, Left, Right);
	const bool bHasError = bIsGuarded && Divisor == 0.0F;
	const bool bIsExpected = bIsGuarded && !bHasError && Numerator / Divisor < Threshold;
	bool bIsResult = !bIsExpected;
	const FConditionEvalDiagnostic Result = Program.Evaluate({}, bIsResult);
	return bHasError ? Result.Error == EEval::DivisionByZero && bIsResult
					 : Result.Error == EEval::None && bIsResult == bIsExpected;
}

bool FConditionReferenceTest::CheckGeneratedFloat(std::mt19937& Random)
{
	constexpr std::array Operations{EOp::Add, EOp::Subtract, EOp::Multiply, EOp::Divide, EOp::Min, EOp::Max};
	const EOp Operation = Operations[Random() % Operations.size()];
	const float Left = MakeFloat(Random);
	const float Right = MakeFloat(Random);
	FBytes Code;
	AppendWord(Code, EOp::PushFloat32, std::bit_cast<std::uint32_t>(Left));
	AppendWord(Code, EOp::PushFloat32, std::bit_cast<std::uint32_t>(Right));
	Code.push_back(static_cast<std::uint8_t>(Operation));
	const bool bHasAbs = Random() % 2 == 0;
	if (bHasAbs)
	{
		Code.push_back(static_cast<std::uint8_t>(EOp::Abs));
	}
	Code.push_back(static_cast<std::uint8_t>(EOp::Return));
	FConditionProgram Program;
	if (Program.Prepare({1, EConditionResultKind::Float32, std::as_bytes(std::span{Code})}).Error != EPrep::None)
	{
		return false;
	}
	float Result = Sentinel;
	const FConditionEvalDiagnostic Diagnostic = Program.Evaluate({}, Result);
	if (Operation == EOp::Divide && Right == 0.0F)
	{
		return Diagnostic.Error == EEval::DivisionByZero && Result == Sentinel;
	}
	const float Expected = Compute(Operation, Left, Right);
	const float Normalized = bHasAbs ? std::fabs(Expected) : Expected;
	return Diagnostic.Error == EEval::None
		&& std::bit_cast<std::uint32_t>(Result) == std::bit_cast<std::uint32_t>(Normalized);
}

bool FConditionReferenceTest::Run()
{
	if (!CheckGolden() || !CheckMalformed() || !CheckLimits())
	{
		std::fputs("Condition VM golden, malformed, or limit case failed\n", stderr);
		return false;
	}
	std::mt19937 Random{Seed};
	for (std::size_t Index = 0; Index < Cases; ++Index)
	{
		if (!CheckGeneratedBool(Random) || !CheckGeneratedFloat(Random))
		{
			std::fprintf(stderr, "Condition VM reference mismatch at case %zu (seed 0x%X)\n", Index, Seed);
			return false;
		}
	}
	std::printf("Condition VM reference passed: golden, malformed cases, caps, %zu Bool + %zu Float32 expressions "
				"(seed 0x%X)\n",
		Cases, Cases, Seed);
	return true;
}
}

int main()
{
	return Nexus::ConditionVM::Tests::FConditionReferenceTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
