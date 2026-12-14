#pragma once
#include "AIRuntime/RuntimePlanningProgram.h"
#include "Goap/GoapActionSet.h"
#include "Htn/HtnDomain.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <array>
namespace Nexus::AIRuntime
{
struct FRuntimePlanningProgramData
{
	FRuntimePlanningProgramData() noexcept {}
	GOAP::FGoapActionSet Goap;
	HTN::FHtnDomain Htn;
	FRuntimePlanningProgramKey Key;
	ConditionVM::FConditionBundleKey ConditionKey;
	EPlanningProgramKind Kind = EPlanningProgramKind::Goap;
	FRuntimePlanningProgramStats Stats;
	RuntimeSupport::FBuffer<FRuntimePlanningFactBinding> Bindings;
	RuntimeSupport::FBuffer<std::byte> Canonical;
	std::size_t ConditionsOffset = 0, ConditionsBytes = 0, RetainedBytes = 0;
	[[nodiscard]] std::span<const std::byte> ConditionBytes() const noexcept { return std::span{Canonical}.subspan(ConditionsOffset, ConditionsBytes); }
};
namespace RuntimePlanningCanonical
{
inline constexpr std::size_t HeaderBytes = 80, GoapBytes = 40, PrimitiveBytes = 40, CompoundBytes = 8, MethodBytes = 28, TaskBytes = 8, BindingBytes = 20;
struct FDecoded
{
	std::array<GOAP::FGoapAction, 64> Goap;
	std::array<HTN::FHtnPrimitive, 64> Primitives;
	std::array<HTN::FHtnCompound, 64> Compounds;
	std::array<HTN::FHtnMethod, 128> Methods;
	std::array<HTN::FHtnTaskRef, 256> Tasks;
	std::array<FRuntimePlanningFactBinding, 64> Bindings;
	FRuntimePlanningProgramInput Input;
	std::span<const std::byte> Conditions;
};
[[nodiscard]] FRuntimePlanningProgramDiagnostic Parse(std::span<const std::byte>, const FRuntimePlanningProgramLimits&, FDecoded&) noexcept;
void Encode(const FRuntimePlanningProgramInput&, std::span<std::byte>) noexcept;
[[nodiscard]] bool Overlap(const void*, std::size_t, const void*, std::size_t) noexcept;
}
}
