#pragma once
#include "AIRuntime/RuntimeAttention.h"
namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t AttentionProtocolVersion = 1;
inline constexpr std::size_t AttentionCommandBytes = 512, AttentionReplyBytes = 512;
// Lifecycle/cancel mutations precede attention; reads observe the post-step snapshot.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeAttentionCommand(const FRuntimeAttentionCommand&, std::span<std::byte>,
																	   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeAttentionCommand(std::span<const std::byte>, FRuntimeAttentionCommand&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeAttentionReply(const FRuntimeAttentionReply&, std::span<std::byte>,
																	 std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeAttentionReply(std::span<const std::byte>, FRuntimeAttentionReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureAttentionFrame(const FRuntimeAttentionFrame&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeAttentionFrame(const FRuntimeAttentionFrame&, std::span<std::byte>,
																	 std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeAttentionFrame(std::span<const std::byte>, FRuntimeAttentionFrameScratch,
																	 FRuntimeAttentionFrame&) noexcept;
} // namespace Nexus::AIRuntime
