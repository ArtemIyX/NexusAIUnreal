#pragma once
#include "AIRuntime/RuntimeActions.h"
#include "AIRuntime/RuntimeTypes.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint32_t ActionsCommandSchema = 390, ActionsReplySchema = 391, ActionsFrameSchema = 392;
inline constexpr std::uint16_t ActionsWireVersion = 1;
struct FRuntimeActionReplyScratch
{
	std::span<FRuntimeActionIntention> Intentions;
	std::span<FRuntimeReservationObservation> Reservations;
};
struct FRuntimeActionsFrameScratch
{
	std::span<FRuntimeMachineObservation> Machines;
	std::span<FRuntimeReservationObservation> Reservations;
};
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeActionsCommand(const FRuntimeActionCommand&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeActionsCommand(std::span<const std::byte>, FRuntimeActionCommand&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeActionsReply(const FRuntimeActionReply&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeActionsReply(std::span<const std::byte>, FRuntimeActionReplyScratch, FRuntimeActionReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureActionsFrame(const FRuntimeActionsFrame&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeActionsFrame(const FRuntimeActionsFrame&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeActionsFrame(std::span<const std::byte>, FRuntimeActionsFrameScratch, FRuntimeActionsFrame&) noexcept;
}
