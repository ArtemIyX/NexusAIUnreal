#pragma once

#include "AIRuntime/RuntimeApi.h"
#include "AIRuntime/RuntimeAgents.h"
#include "AIRuntime/RuntimeUtilityCatalog.h"
#include "AIRuntime/RuntimeTypes.h"
#include "Utility/UtilityAgentObservation.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "Utility/UtilityTargetSample.h"
#include "Utility/Data/Enums/UtilityResultStatus.h"

namespace Nexus::AIRuntime
{
// Enabling Utility reserves this stage ID and one MaxStages slot. It remains in the normal dependency DAG.
inline constexpr std::uint64_t UtilityStageId = 1;
inline constexpr std::size_t UtilityFrameBytes = 36;
inline constexpr std::size_t UtilityDecisionBytes = 206;

struct FUtilityCaptureConfig
{
	std::uint32_t MaxCaptures = 4;
	std::uint32_t MaxCapturesPerSource = 2;
	bool operator==(const FUtilityCaptureConfig&) const = default;
};

struct FRuntimeUtilityConfig
{
	bool bEnabled = false;
	std::uint32_t DecisionBudget = 64;
	std::uint64_t NearPeriodTicks = 10;
	std::uint64_t FarPeriodTicks = 70;
	std::uint32_t HistoryPerAgent = 8;
	FUtilityCatalogConfig Catalog;
	FUtilityCaptureConfig Capture;
	bool operator==(const FRuntimeUtilityConfig&) const = default;
};
struct FUtilityServiceStatus
{
	ERuntimeStatus Status = ERuntimeStatus::Ready;
	Utility::FUtilityProfileError Detail;
	[[nodiscard]] explicit operator bool() const noexcept { return Status != ERuntimeStatus::Ready; }
};
// Profiles are prepared by the caller; canonical catalog leases account for all retained payload/program storage.
struct FUtilityAgentDefinition
{
	Utility::FUtilityRuntimeProfileLease Profile;
	std::span<const std::uint32_t> Bindings;
	bool bFar = false;
};
struct FUtilityDecisionRecord
{
	FAgentLogicalKey Key;
	Utility::FUtilityAgentObservation Observation;
	Utility::EUtilityResultStatus Result = Utility::EUtilityResultStatus::NoChoice;
	double AdjustedScore = 0.0;
};
struct FUtilityServiceFrame
{
	std::uint64_t Tick = 0;
	std::uint32_t Requests = 0;
	std::uint32_t Admitted = 0;
	std::uint32_t Deferred = 0;
	std::uint32_t Waiting = 0;
	std::uint32_t Evaluated = 0;
	std::uint32_t Candidates = 0;
	std::uint32_t Failures = 0;
	bool operator==(const FUtilityServiceFrame&) const = default;
};
struct FUtilityServiceAgentObservation
{
	FAgentLogicalKey Key;
	Utility::FUtilityAgentObservation Agent;
	std::uint64_t ActiveRevision = 0;
	std::uint64_t PreferredRevision = 0;
	std::uint64_t EligibilityCount = 0;
	std::uint64_t DeferralCount = 0;
	Utility::FUtilityProfileError LastError;
	bool bFar = false;
};

// Explicit little-endian fields and IEEE score bits; never serializes handles, pointers, process IDs or padding.
// These value codecs preserve buffers and OutWritten on capacity failure.
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeUtilityDecision(const FUtilityDecisionRecord& Record,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus DecodeUtilityDecision(std::span<const std::byte> Bytes,
	FUtilityDecisionRecord& Out) noexcept;
[[nodiscard]] NEXUSAIRUNTIME_API ERuntimeStatus EncodeUtilityFrame(const FUtilityServiceFrame& Frame,
	std::span<std::byte> Bytes, std::size_t& OutWritten) noexcept;
}
