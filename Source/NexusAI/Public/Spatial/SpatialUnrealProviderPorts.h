#pragma once

#include "AITransport/OwnedMessageLane.h"
#include "AITransport/RequestPorts.h"
#include "AIRuntime/RuntimeProviders.h"
#include "Spatial/SpatialStatus.h"

namespace Nexus::Spatial
{
struct FSpatialUnrealClientConfig
{
	std::uint64_t WorldIdentity = 0;
	std::uint64_t MaxOwnedBytes = 8ULL * 1024 * 1024;
};
struct FSpatialUnrealClientCapacity
{
	std::uint64_t PreparedOwnedBytes = 0;
	std::uint64_t AllocationCount = 0;
	std::uint64_t MaxExposureBytes = 0;
};
[[nodiscard]] NEXUSAI_API ESpatialStatus MeasureSpatialUnrealClient(const FSpatialUnrealClientConfig& Config,
	FSpatialUnrealClientCapacity& Out) noexcept;
struct FSpatialUnrealProviderLinkPorts
{
	AIRuntime::FProviderDescriptor Descriptor;
	RuntimeSupport::TShared<AITransport::FOwnedMessageLane> Controller;
	AITransport::FOwnedMessageConsumer Consumer;
	AITransport::FRequestProducer Requests;
	AITransport::FReplyConsumer Replies;
};
struct FSpatialUnrealClientPorts
{
	FSpatialUnrealProviderLinkPorts Navigation;
	FSpatialUnrealProviderLinkPorts Rays;
};
}
