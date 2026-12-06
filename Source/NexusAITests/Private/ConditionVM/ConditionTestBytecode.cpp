#include "ConditionTestBytecode.h"

#include <bit>

namespace Nexus::ConditionVM::Tests
{
void FConditionTestBytecode::Append(const EConditionOpcode Opcode)
{
	Bytes.push_back(static_cast<std::byte>(Opcode));
}

void FConditionTestBytecode::AppendWord(const EConditionOpcode Opcode, const std::uint32_t Value)
{
	Append(Opcode);
	constexpr unsigned BitsPerByte = 8;
	constexpr std::uint32_t ByteMask = 0xFF;
	for (unsigned Index = 0; Index < sizeof(Value); ++Index)
	{
		Bytes.push_back(static_cast<std::byte>((Value >> (Index * BitsPerByte)) & ByteMask));
	}
}

void FConditionTestBytecode::Push(const bool Value)
{
	Append(EConditionOpcode::PushBool);
	Bytes.push_back(static_cast<std::byte>(Value));
}

void FConditionTestBytecode::Push(const std::int32_t Value)
{
	AppendWord(EConditionOpcode::PushInt32, std::bit_cast<std::uint32_t>(Value));
}

void FConditionTestBytecode::Push(const float Value)
{
	AppendWord(EConditionOpcode::PushFloat32, std::bit_cast<std::uint32_t>(Value));
}
}
