#pragma once

#include "Foliage/Data/Structs/FoliageGridLayout.h"
#include <cstddef>
#include <cstdint>

namespace Nexus::Foliage
{
struct FFoliageCookLayout
{
	static constexpr std::uint32_t Magic = 0x4C464941; // AIFL
	static constexpr std::size_t HeaderBytes = 64;
	static constexpr std::size_t ProfileBytes = 80;
	static constexpr std::size_t InstanceBytes = 144;
	static constexpr std::size_t TileBytes = 32;

	std::uint32_t ProfileCount = 0;
	std::uint32_t InstanceCount = 0;
	std::uint32_t TileCount = 0;
	std::uint32_t ProfileOffset = HeaderBytes;
	std::uint32_t InstanceOffset = 0;
	std::uint32_t TileOffset = 0;
	std::uint32_t End = 0;
	FFoliageGridLayout Grid{};
};
}
