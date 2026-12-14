#pragma once

#include "Spatial/SpatialOverwatchDefinition.h"
#include "Spatial/SpatialStatus.h"
#include <array>
#include <span>

namespace Nexus::Spatial
{
struct FSpatialOverwatchDefinitionValue
{
	FSpatialOverwatchDefinition Definition;
	std::array<std::byte, 62> Bytes{};
	std::uint64_t Revision = 0;
};
class NEXUSSPATIAL_API FSpatialOverwatchDefinitionCodec
{
public:
	static constexpr std::size_t EncodedBytes = 62;
	[[nodiscard]] static ESpatialStatus Cook(const FSpatialOverwatchDefinition& Input, FSpatialOverwatchDefinitionValue& Out) noexcept;
	[[nodiscard]] static ESpatialStatus Decode(std::span<const std::byte> Input, FSpatialOverwatchDefinitionValue& Out) noexcept;
};
}
