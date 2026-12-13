#pragma once

#include "AIRuntime/SpatialClientSession.h"
#include "Spatial/SpatialUnrealProviderClient.h"

namespace Nexus::AIRuntime
{
void PumpSpatialPackageSmoke(const RuntimeSupport::TShared<FSpatialClientSession>& Client,
	Spatial::FSpatialUnrealClientHandle NativeClient, FSpatialRequestProviders CoverProviders,
	FSpatialQueryProviders QueryProviders, std::uint64_t RuntimeTick) noexcept;
}
