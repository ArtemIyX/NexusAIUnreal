#pragma once

#include "Spatial/SpatialCookedQuery.h"

namespace Nexus::Spatial
{
struct FSpatialQueryDefinitionValue
{
	FSpatialQueryDefinition Definition;
	FSpatialCookedQuery::FPayload Bytes{};
	std::uint64_t Revision = 0;
};
// Value preparation validates canonical bytes without allocating an immutable owner.
class NEXUSSPATIAL_API FSpatialQueryDefinitionCodec
{
public:
	static constexpr std::size_t EncodedBytes = FSpatialCookedQuery::PayloadSize;
	[[nodiscard]] static ESpatialStatus Cook(const FSpatialQueryDefinition& Input, FSpatialQueryDefinitionValue& Out) noexcept;
	[[nodiscard]] static ESpatialStatus Decode(std::span<const std::byte> Input, FSpatialQueryDefinitionValue& Out) noexcept;
};
}
