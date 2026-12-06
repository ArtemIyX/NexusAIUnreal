#include "ConditionDecoder.h"

#include "ConditionInstruction.h"
#include "ConditionVM/Scalar/ConditionNumeric.h"

#include <algorithm>
#include <bit>
#include <cstdint>

namespace Nexus::ConditionVM
{
FConditionPrepareDiagnostic FConditionDecoder::Decode(
	const std::span<const std::byte> Bytes, std::vector<FConditionInstruction>& OutInstructions)
{
	OutInstructions.reserve(std::min<std::size_t>(Bytes.size(), FConditionAbi::MaxInstructions));
	std::size_t Offset = 0;
	while (Offset < Bytes.size())
	{
		const FConditionByteOffset Start = static_cast<FConditionByteOffset>(Offset);
		const EConditionOpcode Opcode = static_cast<EConditionOpcode>(Bytes[Offset]);
		if (OutInstructions.size() == FConditionAbi::MaxInstructions)
		{
			return {EConditionPrepareError::InstructionLimitExceeded, Start, Opcode, 0, FConditionAbi::MaxInstructions};
		}
		const std::size_t Width = GetImmediateWidth(Opcode);
		if (Width == InvalidWidth)
		{
			return {EConditionPrepareError::UnknownOpcode, Start, Opcode};
		}
		Offset += OpcodeBytes;
		if (Width > Bytes.size() - Offset)
		{
			return {EConditionPrepareError::TruncatedImmediate, Start, Opcode,
				static_cast<std::uint32_t>(Bytes.size() - Offset), static_cast<std::uint16_t>(Width)};
		}
		const std::uint32_t Immediate = ReadImmediate(Bytes.subspan(Offset, Width));
		Offset += Width;
		if (Opcode == EConditionOpcode::Return && Offset != Bytes.size())
		{
			return {EConditionPrepareError::NonTerminalReturn, Start, Opcode};
		}
		FConditionInstruction Instruction;
		Instruction.Offset = Start;
		Instruction.Opcode = Opcode;
		Instruction.Immediate = Immediate;
		const FConditionPrepareDiagnostic Literal = CheckLiteral(Instruction);
		if (Literal.Error != EConditionPrepareError::None)
		{
			return Literal;
		}
		OutInstructions.push_back(Instruction);
	}
	const FConditionInstruction& Last = OutInstructions.back();
	if (Last.Opcode != EConditionOpcode::Return)
	{
		return {EConditionPrepareError::MissingReturn, Last.Offset, Last.Opcode};
	}
	return LinkBranches(OutInstructions, Bytes.size());
}

std::size_t FConditionDecoder::GetImmediateWidth(const EConditionOpcode Opcode) noexcept
{
	switch (Opcode)
	{
		case EConditionOpcode::PushBool:
			return 1;
		case EConditionOpcode::LoadAgentBool:
		case EConditionOpcode::LoadAgentInt32:
		case EConditionOpcode::LoadAgentFloat32:
		case EConditionOpcode::LoadSquadBool:
		case EConditionOpcode::LoadSquadInt32:
		case EConditionOpcode::LoadSquadFloat32:
		case EConditionOpcode::Jump:
		case EConditionOpcode::JumpIfFalse:
		case EConditionOpcode::JumpIfTrue:
			return ShortBytes;
		case EConditionOpcode::PushInt32:
		case EConditionOpcode::PushFloat32:
		case EConditionOpcode::EventSet:
			return WordBytes;
		case EConditionOpcode::CompareLess:
		case EConditionOpcode::CompareLessEqual:
		case EConditionOpcode::CompareGreater:
		case EConditionOpcode::CompareGreaterEqual:
		case EConditionOpcode::CompareEqual:
		case EConditionOpcode::CompareNotEqual:
		case EConditionOpcode::Add:
		case EConditionOpcode::Subtract:
		case EConditionOpcode::Multiply:
		case EConditionOpcode::Divide:
		case EConditionOpcode::Min:
		case EConditionOpcode::Max:
		case EConditionOpcode::Abs:
		case EConditionOpcode::Clamp01:
		case EConditionOpcode::And:
		case EConditionOpcode::Or:
		case EConditionOpcode::Not:
		case EConditionOpcode::Return:
			return 0;
		case EConditionOpcode::Invalid:
			break;
	}
	return InvalidWidth;
}

std::uint32_t FConditionDecoder::ReadImmediate(const std::span<const std::byte> Bytes) noexcept
{
	std::uint32_t Value = 0;
	unsigned Shift = 0;
	for (const std::byte Byte : Bytes)
	{
		Value |= std::to_integer<std::uint32_t>(Byte) << Shift;
		Shift += BitsPerByte;
	}
	return Value;
}

FConditionPrepareDiagnostic FConditionDecoder::CheckLiteral(const FConditionInstruction& Instruction) noexcept
{
	if (Instruction.Opcode == EConditionOpcode::PushBool && Instruction.Immediate > 1)
	{
		return {
			EConditionPrepareError::InvalidBoolLiteral, Instruction.Offset, Instruction.Opcode, Instruction.Immediate};
	}
	if (Instruction.Opcode == EConditionOpcode::PushFloat32 && !FConditionNumeric::IsFiniteBits(Instruction.Immediate))
	{
		return {
			EConditionPrepareError::NonFiniteLiteral, Instruction.Offset, Instruction.Opcode, Instruction.Immediate};
	}
	return {};
}

FConditionPrepareDiagnostic FConditionDecoder::LinkBranches(
	const std::span<FConditionInstruction> Instructions, const std::size_t ByteCount) noexcept
{
	for (FConditionInstruction& Instruction : Instructions)
	{
		if (Instruction.Opcode != EConditionOpcode::Jump && Instruction.Opcode != EConditionOpcode::JumpIfFalse
			&& Instruction.Opcode != EConditionOpcode::JumpIfTrue)
		{
			continue;
		}
		const FConditionPrepareDiagnostic Diagnostic = LinkBranch(Instruction, Instructions, ByteCount);
		if (Diagnostic.Error != EConditionPrepareError::None)
		{
			return Diagnostic;
		}
	}
	return {};
}

FConditionPrepareDiagnostic FConditionDecoder::LinkBranch(FConditionInstruction& Instruction,
	const std::span<const FConditionInstruction> Instructions, const std::size_t ByteCount) noexcept
{
	const std::int16_t Relative = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(Instruction.Immediate));
	if (Relative <= 0)
	{
		return {EConditionPrepareError::InvalidBranchDisplacement, Instruction.Offset, Instruction.Opcode,
			Instruction.Immediate};
	}
	const std::size_t Offset = Instruction.Offset + OpcodeBytes + ShortBytes + static_cast<std::size_t>(Relative);
	if (Offset >= ByteCount)
	{
		return {EConditionPrepareError::BranchTargetOutsideProgram, Instruction.Offset, Instruction.Opcode,
			static_cast<std::uint32_t>(Offset)};
	}
	const std::span<const FConditionInstruction>::iterator Target =
		std::lower_bound(Instructions.begin(), Instructions.end(), Offset, StartsBefore);
	if (Target == Instructions.end() || Target->Offset != Offset)
	{
		return {EConditionPrepareError::BranchTargetNotInstruction, Instruction.Offset, Instruction.Opcode,
			static_cast<std::uint32_t>(Offset)};
	}
	Instruction.Target = static_cast<FConditionInstructionIndex>(Target - Instructions.begin());
	return {};
}

bool FConditionDecoder::StartsBefore(const FConditionInstruction& Instruction, const std::size_t Offset) noexcept
{
	return Instruction.Offset < Offset;
}
}
