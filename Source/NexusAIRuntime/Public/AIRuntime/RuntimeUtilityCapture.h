#pragma once

#include "AIRuntime/RuntimeUtility.h"
#include "Utility/UtilityDecisionCapture.h"

namespace Nexus::AIRuntime
{
inline constexpr std::size_t MaxUtilityCaptureBytes = 264 * 1024;
inline constexpr std::size_t UtilityCaptureEnvelopeBytes = 224;
inline constexpr std::size_t UtilityCaptureReplyHeaderBytes = 242;
inline constexpr std::size_t MaxUtilityCaptureChunkBytes = 3840;
struct FUtilityCaptureToken
{
	FAgentLogicalKey Agent;
	std::uint64_t Generation = 0;
	bool operator==(const FUtilityCaptureToken&) const = default;
};
enum class EUtilityCaptureState : std::uint8_t { Pending, Ready };
struct FUtilityCaptureArtifact
{
	FUtilityCaptureToken Token;
	FUtilityDecisionRecord PostDecision;
	Utility::FUtilityDecisionCapture DecisionInputs;
};
struct FUtilityCaptureReply
{
	std::uint64_t Generation = 0;
	EUtilityCaptureState State = EUtilityCaptureState::Pending;
	std::uint32_t TotalBytes = 0;
	std::uint32_t Offset = 0;
	// Borrows the reply bytes only until the caller copies them into bounded assembly storage.
	std::span<const std::byte> Chunk;
};
class NEXUSAIRUNTIME_API FUtilityCaptureCodec final
{
public:
	[[nodiscard]] static Utility::FUtilityProfileError Measure(const FUtilityCaptureArtifact& Artifact, std::size_t& OutBytes) noexcept;
	[[nodiscard]] static Utility::FUtilityProfileError Write(const FUtilityCaptureArtifact& Artifact, std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
	[[nodiscard]] static Utility::FUtilityProfileError LoadScalar(std::span<const std::byte> Bytes, FUtilityCaptureArtifact& Out) noexcept;
};
}
