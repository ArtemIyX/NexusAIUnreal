#pragma once

#include "AIRuntime/RuntimeConfig.h"

namespace Nexus::AIRuntime
{
struct FSpatialSourceVisibility
{
	std::uint64_t Tick = 0;
	std::uint32_t PublishedPrefix = 0;
	bool operator==(const FSpatialSourceVisibility&) const = default;
};
struct FSpatialReplayProvider
{
	FProviderDescriptor Descriptor;
	std::uint32_t QueueSlots = 0;
};
struct FSpatialReplaySetup
{
	FRuntimeConfig Config;
	std::uint64_t InitialTileIncarnation = 1;
	std::uint64_t InitialProviderIncarnation = 1;
	std::uint64_t InitialPinOrdinal = 1;
	std::uint32_t Providers = 0;
	std::uint32_t ManifestCount = 0;
	std::uint32_t DispatchCount = 0;
	std::array<FSpatialReplayProvider, 8> Links{};
};
struct FSpatialReplaySource
{
	FSpatialSourceKey Key;
	std::span<const std::byte> Bytes;
};
struct FSpatialReplayDispatch
{
	FSpatialDispatchRecord Record;
	std::span<const std::byte> Bytes;
};
}
