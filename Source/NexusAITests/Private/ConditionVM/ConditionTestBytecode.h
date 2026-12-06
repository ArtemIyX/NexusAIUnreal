#pragma once

#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Nexus::ConditionVM::Tests
{
class FConditionTestBytecode
{
public:
	void Append(EConditionOpcode Opcode);
	void AppendWord(EConditionOpcode Opcode, std::uint32_t Value);
	void Push(bool Value);
	void Push(std::int32_t Value);
	void Push(float Value);
	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return Bytes; }

private:
	std::vector<std::byte> Bytes;
};
}
