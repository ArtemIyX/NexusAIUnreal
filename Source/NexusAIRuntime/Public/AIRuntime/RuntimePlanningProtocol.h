#pragma once
#include "AIRuntime/RuntimePlanning.h"
#include "AIRuntime/RuntimeTypes.h"
namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t PlanningCommandSchema = 400, PlanningReplySchema = 401, PlanningFrameSchema = 402;
inline constexpr std::uint16_t PlanningWireVersion = 1;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodePlanningCommand(const FRuntimePlanningCommand&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodePlanningCommand(std::span<const std::byte>, FRuntimePlanningCommand&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodePlanningReply(const FRuntimePlanningReply&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodePlanningReply(std::span<const std::byte>, FRuntimePlanningReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasurePlanningFrame(const FRuntimePlanningFrame&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodePlanningFrame(const FRuntimePlanningFrame&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodePlanningFrame(std::span<const std::byte>, std::span<FRuntimePlanningPlanValue>, FRuntimePlanningFrame&) noexcept;
}
