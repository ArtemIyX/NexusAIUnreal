#pragma once

#include "AIRuntime/RuntimeUtility.h"
#include "AIRuntime/RuntimeUtilityCatalog.h"
#include "AIRuntime/RuntimeUtilityCapture.h"

#include <array>

namespace Nexus::AIRuntime
{
enum class EUtilityCommand : std::uint8_t
{
	Register,
	Remove,
	SelectRevision,
	SetFacts,
	ReplaceTargets,
	Wake,
	Complete,
	ReadObservation,
	SetFar,
	ArmCapture,
	ReadCaptureChunk,
	ReleaseCapture
};
enum class EUtilityWireSchema : std::uint32_t
{
	Command = 0x4E550101,
	Reply = 0x4E550102,
	Profile = 0x4E550103,
	Targets = 0x4E550104
};
inline constexpr std::uint16_t UtilityProtocolVersion = 1;
inline constexpr std::size_t UtilityProtocolMaxFacts = 64;
inline constexpr std::size_t UtilityProtocolMaxTargets = 16;
inline constexpr std::size_t UtilityProtocolMaxProfileBytes = 256 * 1024;
inline constexpr std::size_t UtilityProtocolReplyBytes = 223;

struct FUtilityCommandView
{
	EUtilityCommand Kind = EUtilityCommand::ReadObservation;
	std::uint64_t LogicalId = 0;
	std::uint64_t Incarnation = 0;
	FUtilityRevisionKey Revision;
	std::span<const std::uint32_t> Bindings;
	std::span<const Utility::FUtilityFactSample> Facts;
	std::span<const Utility::FUtilityTargetSample> Targets;
	std::span<const std::byte> ProfileBytes;
	std::uint64_t TargetSequence = 0;
	bool bFar = false;
	bool bWake = true;
	std::uint64_t CaptureGeneration = 0;
	std::uint32_t CaptureOffset = 0;
	std::uint16_t CaptureLength = 0;
};
struct FUtilityCommandScratch
{
	std::array<std::uint32_t, UtilityProtocolMaxFacts> Bindings;
	std::array<Utility::FUtilityFactSample, UtilityProtocolMaxFacts> Facts;
	std::array<Utility::FUtilityTargetSample, UtilityProtocolMaxTargets> Targets;
	std::array<std::array<Utility::FUtilityFactSample, UtilityProtocolMaxFacts>, UtilityProtocolMaxTargets> TargetFacts;
};
struct FUtilityCommandSizes
{
	std::size_t PayloadBytes = 0;
	std::size_t SnapshotBytes = 0;
	bool operator==(const FUtilityCommandSizes&) const = default;
};
struct FUtilityCommandReply
{
	EUtilityCommand Kind = EUtilityCommand::ReadObservation;
	ERuntimeStatus Status = ERuntimeStatus::Ready;
	Utility::FUtilityProfileError Detail;
	std::uint64_t Tick = 0;
	FUtilityDecisionRecord Decision;
	FUtilityCaptureReply Capture;
};

[[nodiscard]] inline bool IsUtilityReplyFor(const FUtilityCommandReply& Reply, FAgentLogicalKey CurrentAgent) noexcept
{
	return Reply.Decision.Key == CurrentAgent;
}

// Profile/target bytes belong to the immutable request snapshot; transport publication revision is independent.
// Decode output spans borrow Scratch or Snapshot only until the caller finishes processing this command.
// All codec errors preserve caller buffers, Scratch and outputs.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeUtilityCommand(const FUtilityCommandView& Command,
	std::span<std::byte> Payload, std::span<std::byte> Snapshot, FUtilityCommandSizes& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeUtilityCommand(std::span<const std::byte> Payload,
	std::span<const std::byte> Snapshot, FUtilityCommandScratch& Scratch, FUtilityCommandView& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeUtilityReply(const FUtilityCommandReply& Reply,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeUtilityReply(std::span<const std::byte> Bytes,
	FUtilityCommandReply& Out) noexcept;
}
