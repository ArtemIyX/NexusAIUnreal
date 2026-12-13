#pragma once
#include "AIRuntime/RuntimeStimulus.h"

namespace Nexus::AIRuntime
{
inline constexpr std::uint16_t StimulusProtocolVersion = 1;
struct FStimulusCommandScratch
{
	std::span<FRuntimeStimulusAmbient> Desired;
};
// Successful decode views borrow only caller storage/input; failure preserves all outputs and scratch.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeStimulusCommand(const FStimulusCommandView& Value,
	std::span<std::byte> Payload, std::span<std::byte> Snapshot, std::size_t& OutPayload, std::size_t& OutSnapshot) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeStimulusCommand(std::span<const std::byte> Payload,
	std::span<const std::byte> Snapshot, FStimulusCommandScratch Scratch, FStimulusCommandView& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeStimulusReply(const FStimulusCommandReply& Value,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeStimulusReply(std::span<const std::byte> Bytes,
	FStimulusCommandReply& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus MeasureStimulusFrame(const FStimulusFrameView& Value, std::size_t& OutBytes) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeStimulusFrame(const FStimulusFrameView& Value,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeStimulusFrame(std::span<const std::byte> Bytes,
	FStimulusFrameScratch Scratch, FStimulusFrameView& Out) noexcept;
}
