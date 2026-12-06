#pragma once

#include "Blackboard/Data/Enums/BlackboardKind.h"
#include "Blackboard/Data/BlackboardTypes.h"

#include <span>

namespace Nexus::Blackboard
{
struct FBlackboardKeyMetadata;

class FBlackboardLayoutHasher
{
public:
	[[nodiscard]] static FBlackboardLayoutHash HashLayout(
		EBlackboardKind Kind, std::span<const FBlackboardKeyMetadata> Keys, FBlackboardSize Stride) noexcept;

private:
	static constexpr FBlackboardLayoutHash Basis = 2166136261U;
	static constexpr FBlackboardLayoutHash Prime = 16777619U;

	void AppendByte(std::uint8_t Byte) noexcept;
	void AppendU16(std::uint16_t Value) noexcept;
	void AppendKey(const FBlackboardKeyMetadata& Key) noexcept;

	FBlackboardLayoutHash Hash = Basis;
};
}
