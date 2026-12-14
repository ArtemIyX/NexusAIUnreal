#pragma once

#include "Spatial/SpatialRevision.h"
#include "Spatial/SpatialStatus.h"

#include <cstddef>
#include <span>

namespace Nexus::Spatial
{
class NEXUSSPATIAL_API FSpatialProviderRevisionCodec
{
public:
	static constexpr std::size_t EncodedBytes = 5 * sizeof(std::uint64_t);
	// Exactly five little-endian uint64 fields: key world, key tile, tile, navigation, collision.
	// Invalid revisions or spans other than EncodedBytes preserve the entire caller output.
	[[nodiscard]] static ESpatialStatus Encode(const FSpatialRevision& Revision, std::span<std::byte> Out) noexcept;
	[[nodiscard]] static ESpatialStatus Decode(std::span<const std::byte> Bytes, FSpatialRevision& Out) noexcept;
};
static_assert(FSpatialProviderRevisionCodec::EncodedBytes == 40);
}
