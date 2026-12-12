#pragma once

#include <cstdint>

namespace Nexus::Spatial
{
struct FSpatialCoverIndexEntry
{
	std::uint64_t Key = 0;
	std::uint16_t Point = 0; // Index into GetPoints().
};
}
