#pragma once

#include "Utility/UtilityDecisionCapture.h"

namespace Nexus::Utility
{
class NEXUSUTILITY_API FUtilityDecisionCaptureCodec
{
	// Fixed field bounds leave room for an external envelope inside a 264 KiB artifact.
	static constexpr std::size_t HeaderBytes = 96;
	static constexpr std::size_t FactBytes = 8 + FUtilityProfileLimits::MaxFacts * (1 + 8);
	static constexpr std::size_t TargetBytes = 8 + 8 + 1 + FactBytes;
	static constexpr std::size_t CooldownBytes = 4 + 8;
	static constexpr std::size_t ResultBytes = 64;

public:
	static constexpr std::size_t MaxEncodedBytes = FUtilityProfileLimits::MaxCookedBytes + HeaderBytes + FactBytes
		+ FUtilityRuntimeEvaluator::MaxTargets * TargetBytes
		+ FUtilityProfileLimits::MaxOptions * CooldownBytes + ResultBytes;

	// CountLimit covers bounds and short full outputs; malformed fields use the existing profile statuses.
	// Every failure preserves output values and destination bytes. Callers serialize access to Capture.
	[[nodiscard]] static FUtilityProfileError Measure(const FUtilityDecisionCapture& Capture,
		std::size_t& OutBytes) noexcept;
	[[nodiscard]] static FUtilityProfileError Write(const FUtilityDecisionCapture& Capture,
		std::span<std::byte> Out, std::size_t& OutWritten) noexcept;
	// EOF writes zero bytes. Offset beyond EOF and all failures preserve output bytes and count.
	[[nodiscard]] static FUtilityProfileError WriteRange(const FUtilityDecisionCapture& Capture,
		std::size_t Offset, std::span<std::byte> Out, std::size_t& OutWritten) noexcept;
	// Cold allocation only; the owned result survives every original owner.
	[[nodiscard]] static FUtilityProfileError LoadScalar(std::span<const std::byte> Bytes,
		FUtilityDecisionCapture& OutCapture) noexcept;

private:
	struct FWire;
	[[nodiscard]] static FUtilityProfileError Transfer(FWire& Wire, FUtilityDecisionCapture& Capture) noexcept;
};
static_assert(FUtilityDecisionCaptureCodec::MaxEncodedBytes == 266060);
}
