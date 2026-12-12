#pragma once

#include "ConditionVM/Data/Structs/ConditionPrepareDiagnostic.h"

#include <cstddef>
#include <span>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::ConditionVM
{
struct FConditionInstruction;

class FConditionDecoder
{
public:
	[[nodiscard]] static FConditionPrepareDiagnostic Decode(
		std::span<const std::byte> Bytes, RuntimeSupport::FBuffer<FConditionInstruction>& OutInstructions) noexcept;

private:
	static constexpr std::size_t OpcodeBytes = 1;
	static constexpr std::size_t ShortBytes = 2;
	static constexpr std::size_t WordBytes = 4;
	static constexpr unsigned BitsPerByte = 8;
	static constexpr std::size_t InvalidWidth = WordBytes + 1;

	[[nodiscard]] static std::size_t GetImmediateWidth(EConditionOpcode Opcode) noexcept;
	[[nodiscard]] static std::uint32_t ReadImmediate(std::span<const std::byte> Bytes) noexcept;
	[[nodiscard]] static FConditionPrepareDiagnostic CheckLiteral(const FConditionInstruction& Instruction) noexcept;
	[[nodiscard]] static FConditionPrepareDiagnostic LinkBranches(
		std::span<FConditionInstruction> Instructions, std::size_t ByteCount) noexcept;
	[[nodiscard]] static FConditionPrepareDiagnostic LinkBranch(FConditionInstruction& Instruction,
		std::span<const FConditionInstruction> Instructions, std::size_t ByteCount) noexcept;
	[[nodiscard]] static bool StartsBefore(const FConditionInstruction& Instruction, std::size_t Offset) noexcept;
};
}
