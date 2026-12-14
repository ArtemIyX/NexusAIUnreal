#pragma once
#include "AIRuntime/RuntimeVision.h"
namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t VisionProtocolVersion = 1;
inline constexpr std::size_t VisionReplyBytes = 512, VisionFrameHeaderBytes = 384;
inline constexpr std::size_t VisionObservationWireBytes = 75, VisionTransitionWireBytes = 84;
// Failure preserves every output/count/scratch element. Decoded spans borrow caller bytes and scratch.
// Complete-frame SampleTick must equal owner admission tick; time-only advancement never resubmits old poses.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionCommand(const FVisionCommandView&, std::span<std::byte> Payload,
																	std::span<std::byte> Snapshot, std::size_t& OutPayload,
																	std::size_t& OutSnapshot) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionCommand(std::span<const std::byte> Payload, std::span<const std::byte> Snapshot,
																	FVisionFrameScratch, FVisionCommandView&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionReply(const FVisionCommandReply&, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionReply(std::span<const std::byte>, FVisionCommandReply&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureVisionOutput(const FRuntimeVisionOutputView&, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionOutput(const FRuntimeVisionOutputView&, std::span<std::byte>,
																   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionOutput(std::span<const std::byte>, FVisionOutputScratch,
																   FRuntimeVisionOutputView&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionProviderRequest(const FVisionProviderRequestView&, std::span<std::byte>,
																			std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionProviderRequest(std::span<const std::byte>, FVisionProviderScratch,
																			FVisionProviderRequestView&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionProviderResult(const FVisionProviderResultView&, std::span<std::byte>,
																		   std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionProviderResult(std::span<const std::byte>, FVisionProviderScratch,
																		   FVisionProviderResultView&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeVisionProviderAck(FProviderWireKey, std::span<std::byte>, std::size_t&) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeVisionProviderAck(std::span<const std::byte>, FProviderWireKey&) noexcept;
} // namespace Nexus::AIRuntime
