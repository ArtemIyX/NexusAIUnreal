#pragma once

#include "UtilityBoundFact.h"
#include "Utility/Profile/UtilityFactType.h"
#include "Utility/Profile/UtilityProfileOption.h"
#include "ConditionVM/Data/Enums/ConditionOpcode.h"

#include <span>

namespace Nexus::Utility
{
class FUtilityConditionCode
{
public:
	void AddClause(const FUtilityBoundFact& Binding, EUtilityFactType Type, const FUtilityGateClause& Clause) noexcept;
	void Opcode(ConditionVM::EConditionOpcode Opcode) noexcept;
	void LiteralBool(bool bValue) noexcept;

	[[nodiscard]] std::span<const std::byte> GetBytes() const noexcept { return std::span{Bytes}.first(Size); }

private:
	void Byte(std::uint8_t Value) noexcept;
	void Load(ConditionVM::EConditionOpcode Operation, Blackboard::FBlackboardOffset Offset) noexcept;
	void Literal32(ConditionVM::EConditionOpcode Operation, std::uint32_t Value) noexcept;
	void AddComparison(const FUtilityBoundFact& Binding, EUtilityFactType Type, const FUtilityGateClause& Clause) noexcept;

	static constexpr FUtilityIndex MaxClauseBytes = 14;
	static constexpr FUtilityIndex MaxBytes = FUtilityProfileLimits::MaxGateClauses * MaxClauseBytes + 3;
	std::array<std::byte, MaxBytes> Bytes{};
	FUtilityIndex Size = 0;
};
}
