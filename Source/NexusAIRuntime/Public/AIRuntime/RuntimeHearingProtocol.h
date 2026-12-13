#pragma once
#include "AIRuntime/RuntimeHearing.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t HearingProtocolVersion = 1;
inline constexpr std::size_t HearingAcousticPayloadBytes = 16, HearingCommandBytes = 256, HearingReplyBytes = 512;
inline constexpr std::size_t HearingFrameWireHeaderBytes = 96, HearingSourceWireBytes = 24, HearingGroupWireBytes = 29,
							 HearingResultWireBytes = 256;
// Mutations (including release/remove/cancel) apply before reception; reads observe the post-step snapshot.
// A same-tick release wins over a read in either wire order. Await the read reply before releasing bytes that must be retained.
// All codecs are allocation-free. Failure preserves destinations, counts and decoded outputs.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeHearingAcousticPayload(const FHearingAcousticPayload&, std::span<std::byte>,
																			 std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeHearingAcousticPayload(std::span<const std::byte>, FHearingAcousticPayload&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeHearingCommand(const FHearingCommandView&, std::span<std::byte>,
																	 std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeHearingCommand(std::span<const std::byte>, FHearingCommandView&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeHearingReply(const FHearingCommandReply&, std::span<std::byte>,
																   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeHearingReply(std::span<const std::byte>, FHearingCommandReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureHearingFrame(const FHearingFrameView&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeHearingFrame(const FHearingFrameView&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeHearingFrame(std::span<const std::byte>, FHearingFrameScratch,
																   FHearingFrameView&) noexcept;
} // namespace Nexus::AIRuntime
