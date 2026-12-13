#pragma once
#include "AIRuntime/RuntimeBeliefs.h"
namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t BeliefsProtocolVersion = 1;
inline constexpr std::size_t BeliefsCommandBytes = 1024, BeliefsReplyBytes = 4096;
// Common aliases are valid only without Attention. All reads follow mutations and belief update.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBeliefsCommand(const FRuntimeBeliefsCommand&, std::span<std::byte>,
																	 std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBeliefsCommand(std::span<const std::byte>, FRuntimeBeliefsCommand&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBeliefsReply(const FRuntimeBeliefsReply&, std::span<std::byte>,
																   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBeliefsReply(std::span<const std::byte>, FRuntimeBeliefsReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureBeliefsFrame(const FRuntimeBeliefsFrame&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeBeliefsFrame(const FRuntimeBeliefsFrame&, std::span<std::byte>,
																   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeBeliefsFrame(std::span<const std::byte>, FRuntimeBeliefsFrameScratch,
																   FRuntimeBeliefsFrame&) noexcept;
} // namespace Nexus::AIRuntime
