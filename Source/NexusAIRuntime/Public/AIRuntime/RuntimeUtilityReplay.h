#pragma once

#include "AIRuntime/RuntimeUtility.h"

namespace Nexus::AIRuntime
{
struct FUtilityReplaySetup
{
	std::uint64_t NextAgentOrdinal = 1;
	FRuntimeUtilityConfig InitialUtility;
	std::uint32_t ManifestCount = 0;
	std::uint64_t NextCaptureOrdinal = 1;
};
struct FUtilityCatalogVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FUtilityCatalogVisibility&) const = default;
};
struct FUtilityReplayRevisionView
{
	FUtilityRevisionKey Key;
	std::span<const std::byte> CanonicalBytes;
};
}
