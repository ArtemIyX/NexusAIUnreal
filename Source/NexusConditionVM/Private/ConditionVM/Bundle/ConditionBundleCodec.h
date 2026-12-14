#pragma once
#include "ConditionVM/ConditionBundle.h"

namespace Nexus::ConditionVM::ConditionBundleCodecDetail
{
inline constexpr std::size_t HeaderBytes = 64, FieldBytes = 8, ProgramBytes = 24;
inline constexpr std::uint32_t Magic = 0x3142434e;
struct FWriter
{
	std::span<std::byte> Bytes; std::size_t Offset = 0;
	void Put(std::uint64_t Value, unsigned Width) noexcept;
	void Raw(std::span<const std::byte>) noexcept;
};
struct FDecoded
{
	FConditionBundleKey Key;
	std::array<Blackboard::FBlackboardKeyDefinition, ConditionBundleMaxFieldsPerLayout> Agent, Squad;
	std::array<FConditionBundleProgramInput, ConditionBundleMaxPrograms> Programs;
	std::size_t AgentCount = 0, SquadCount = 0, ProgramCount = 0;
	[[nodiscard]] FConditionBundleInput View() const noexcept { return {Key, std::span{Agent}.first(AgentCount), std::span{Squad}.first(SquadCount), std::span{Programs}.first(ProgramCount)}; }
};
[[nodiscard]] bool ValidLimits(const FConditionBundleLimits&) noexcept;
[[nodiscard]] FConditionBundleDiagnostic Read(std::span<const std::byte>, const FConditionBundleLimits&, FDecoded&) noexcept;
void WriteLayout(FWriter&, const Blackboard::FBlackboardLayout&) noexcept;
[[nodiscard]] std::size_t LayoutBytes(const Blackboard::FBlackboardLayout&) noexcept;
}
