#include "ConditionVM/ConditionProgram.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <type_traits>

namespace Nexus::ConditionVM::Tests
{
class FConditionVerifierFuzzTest
{
public:
	[[nodiscard]] static bool Run();

private:
	using EKind = EConditionResultKind;
	using EPrep = EConditionPrepareError;
	using EEval = EConditionEvalError;
	static constexpr unsigned Seed = 0xC06F022;
	static constexpr std::size_t Cases = 12'288;
	static constexpr std::size_t Modes = 3;
	static constexpr std::size_t ExtraBytes = 17;
	static constexpr std::size_t Mutations = 4;
	static constexpr std::array<std::uint8_t, 13> BoolCode{
		0x01, 1, 0x41, 0x05, 0, 0x01, 1, 0x40, 0x02, 0, 0x01, 0, 0x7F};
	static constexpr std::array<std::uint8_t, 12> FloatCode{0x03, 0, 0, 0x80, 0x3F, 0x03, 0, 0, 0, 0, 0x2B, 0x7F};

	[[nodiscard]] static bool Check(std::span<const std::uint8_t> Bytes, EKind Kind, bool& bIsAccepted);
	[[nodiscard]] static bool CheckTrace(const FConditionProgram& Program, const FConditionTraceResult& Result,
		std::span<const FConditionTraceEntry> Entries);
	static void PrintFailure(std::size_t Index, EKind Kind, std::span<const std::uint8_t> Bytes);

	template <typename T> [[nodiscard]] static bool CheckEvaluation(const FConditionProgram& Program, const T Sentinel)
	{
		std::array<FConditionTraceEntry, FConditionAbi::MaxInstructions> Entries{};
		T Plain = Sentinel;
		T Explained = Sentinel;
		const FConditionEvalDiagnostic Direct = Program.Evaluate({}, Plain);
		const FConditionTraceResult Trace = Program.EvaluateTraced({}, Explained, Entries);
		const FConditionEvalDiagnostic& Traced = Trace.Diagnostic;
		if (Direct.Error != Traced.Error || Direct.Offset != Traced.Offset || Direct.Opcode != Traced.Opcode
			|| Direct.BlackboardError != Traced.BlackboardError || !CheckTrace(Program, Trace, Entries))
		{
			return false;
		}
		if constexpr (std::is_same_v<T, float>)
		{
			if (std::bit_cast<std::uint32_t>(Plain) != std::bit_cast<std::uint32_t>(Explained))
			{
				return false;
			}
		}
		return Plain == Explained && (Direct.Error == EEval::None || Plain == Sentinel);
	}
};

bool FConditionVerifierFuzzTest::CheckTrace(const FConditionProgram& Program, const FConditionTraceResult& Result,
	const std::span<const FConditionTraceEntry> Entries)
{
	if (Result.Executed == 0 || Result.Executed > Program.GetInstructionCount() || Result.Written != Result.Executed
		|| Result.bIsTruncated)
	{
		return false;
	}
	for (std::size_t Index = 1; Index < Result.Written; ++Index)
	{
		if (Entries[Index - 1].Offset >= Entries[Index].Offset)
		{
			return false;
		}
	}
	const FConditionTraceEntry& Last = Entries[Result.Written - 1];
	if (Result.Diagnostic.Error == EEval::None)
	{
		return Last.Opcode == EConditionOpcode::Return && Last.Error == EEval::None;
	}
	return Last.Offset == Result.Diagnostic.Offset && Last.Opcode == Result.Diagnostic.Opcode
		&& Last.Error == Result.Diagnostic.Error && Last.BlackboardError == Result.Diagnostic.BlackboardError;
}

bool FConditionVerifierFuzzTest::Check(const std::span<const std::uint8_t> Bytes, const EKind Kind, bool& bIsAccepted)
{
	const FConditionProgramDefinition Definition{FConditionAbi::Version, Kind, std::as_bytes(Bytes)};
	FConditionProgram Program;
	FConditionProgram Repeat;
	const FConditionPrepareDiagnostic First = Program.Prepare(Definition);
	const FConditionPrepareDiagnostic Second = Repeat.Prepare(Definition);
	if (First.Error != Second.Error || First.Offset != Second.Offset || First.Opcode != Second.Opcode
		|| First.Operand != Second.Operand || First.Limit != Second.Limit)
	{
		return false;
	}
	bIsAccepted = First.Error == EPrep::None;
	if (!bIsAccepted)
	{
		return !Program.IsPrepared() && Program.GetInstructionCount() == 0 && !Repeat.IsPrepared()
			&& Repeat.GetInstructionCount() == 0;
	}
	return Program.IsPrepared() && Repeat.IsPrepared() && Program.GetInstructionCount() == Repeat.GetInstructionCount()
		&& Program.GetInstructionCount() <= FConditionAbi::MaxInstructions
		&& Program.GetMaxStackDepth() <= FConditionAbi::MaxStackSlots
		&& (Kind == EKind::Bool ? CheckEvaluation(Program, true) : CheckEvaluation(Program, 23.0F));
}

void FConditionVerifierFuzzTest::PrintFailure(
	const std::size_t Index, const EKind Kind, const std::span<const std::uint8_t> Bytes)
{
	std::fprintf(stderr, "Condition VM arbitrary-byte case %zu (seed 0x%X, result kind %u, %zu bytes) failed:", Index,
		Seed, static_cast<unsigned>(Kind), Bytes.size());
	for (const std::uint8_t Byte : Bytes)
	{
		std::fprintf(stderr, " %02X", static_cast<unsigned>(Byte));
	}
	std::fputc('\n', stderr);
}

bool FConditionVerifierFuzzTest::Run()
{
	std::mt19937 Random{Seed};
	std::size_t Accepted = 0;
	std::size_t Rejected = 0;
	for (std::size_t Index = 0; Index < Cases; ++Index)
	{
		const EKind Kind = Random() % 2 == 0 ? EKind::Bool : EKind::Float32;
		const std::span<const std::uint8_t> Base =
			Kind == EKind::Bool ? std::span<const std::uint8_t>{BoolCode} : std::span<const std::uint8_t>{FloatCode};
		std::array<std::uint8_t, FConditionAbi::MaxBytecodeBytes + ExtraBytes> Storage{};
		std::span<std::uint8_t> Bytes{Storage};
		switch (Index % Modes)
		{
			case 0:
				Bytes = Bytes.first(Random() % (Bytes.size() + 1));
				for (std::uint8_t& Byte : Bytes)
				{
					Byte = static_cast<std::uint8_t>(Random());
				}
				break;
			case 1:
				Bytes = Bytes.first(Base.size());
				std::ranges::copy(Base, Bytes.begin());
				for (std::size_t Change = 0; Change < 1 + Index % Mutations; ++Change)
				{
					Bytes[Random() % Bytes.size()] = static_cast<std::uint8_t>(Random());
				}
				Bytes = Bytes.first(Random() % (Bytes.size() + 1));
				break;
			default:
				Bytes = Bytes.first(Base.size());
				std::ranges::copy(Base, Bytes.begin());
				break;
		}

		bool bIsAccepted = false;
		if (!Check(Bytes, Kind, bIsAccepted) || (Index % Modes == Modes - 1 && !bIsAccepted))
		{
			PrintFailure(Index, Kind, Bytes);
			return false;
		}
		Accepted += static_cast<std::size_t>(bIsAccepted);
		Rejected += static_cast<std::size_t>(!bIsAccepted);
	}
	std::printf("Condition VM arbitrary-byte probe: %zu cases, %zu accepted and bounded, %zu rejected (seed 0x%X)\n",
		Cases, Accepted, Rejected, Seed);
	return Accepted != 0 && Rejected != 0;
}
}

int main()
{
	return Nexus::ConditionVM::Tests::FConditionVerifierFuzzTest::Run() ? EXIT_SUCCESS : EXIT_FAILURE;
}
