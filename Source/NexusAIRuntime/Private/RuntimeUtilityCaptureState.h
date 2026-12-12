#pragma once

#include "AIRuntime/RuntimeUtilityCapture.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::AIRuntime
{
struct FUtilityCaptureSlot
{
	FUtilityCaptureToken Token;
	FUtilityDecisionRecord PostDecision;
	Utility::FUtilityProfileError Error;
	std::size_t AgentIndex = 0;
	std::uint32_t Bytes = 0;
	bool bOccupied = false;
	bool bArmed = false;
};
struct FRuntimeUtilityCaptureState
{
	static constexpr std::size_t NotFound = static_cast<std::size_t>(-1);
	[[nodiscard]] static ERuntimeStatus Measure(FUtilityCaptureConfig InConfig, std::uint64_t Budget, std::uint64_t& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Prepare(FUtilityCaptureConfig Config) noexcept;
	[[nodiscard]] ERuntimeStatus Arm(FAgentLogicalKey Agent, std::size_t AgentIndex, FUtilityCaptureToken& Out) noexcept;
	[[nodiscard]] ERuntimeStatus Release(FUtilityCaptureToken Token) noexcept;
	[[nodiscard]] ERuntimeStatus Read(FUtilityCaptureToken Token, std::uint32_t Offset, std::uint16_t Length, std::size_t ReplyCapacity,
		FUtilityCaptureReply& Out, FUtilityDecisionRecord& OutDecision, Utility::FUtilityProfileError& OutError) const noexcept;
	[[nodiscard]] std::size_t Pending(std::size_t AgentIndex) const noexcept;
	[[nodiscard]] Utility::FUtilityProfileError Complete(std::size_t Index, const FUtilityDecisionRecord& PostDecision) noexcept;
	void Remove(std::size_t AgentIndex) noexcept;
	void RemoveSource(FAgentSourceKey Source) noexcept;
	void Clear() noexcept;
	FUtilityCaptureConfig Config;
	RuntimeSupport::FBuffer<FUtilityCaptureSlot> Slots;
	RuntimeSupport::FBuffer<std::byte> Bytes;
	Utility::FUtilityDecisionCapture Scratch;
	std::uint64_t NextOrdinal = 1;
};
}
