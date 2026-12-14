#pragma once

#include "Foliage/Data/Structs/FoliageCookedData.h"

namespace Nexus::Foliage
{
class FFoliageByteReader;
class FFoliageByteWriter;

class FFoliageCookRecords
{
public:
	static void Sort(FFoliageCookedData& Data);
	[[nodiscard]] static bool Validate(const FFoliageCookedData& Data) noexcept;
	static void Write(const FFoliageCookedData& Data, FFoliageByteWriter& Writer);
	[[nodiscard]] static bool ReadProfiles(
		FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliageProfile>& Profiles);
	[[nodiscard]] static bool ReadInstances(
		FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliagePlacement>& Instances);
	[[nodiscard]] static bool ReadTiles(FFoliageByteReader& Reader, RuntimeSupport::FBuffer<FFoliageTile>& Tiles);

	[[nodiscard]] static bool ProfileLess(const FFoliageProfile& A, const FFoliageProfile& B) noexcept;
	[[nodiscard]] static bool InstanceLess(const FFoliagePlacement& A, const FFoliagePlacement& B) noexcept;
	[[nodiscard]] static bool TileLess(const FFoliageTile& A, const FFoliageTile& B) noexcept;
	[[nodiscard]] static bool IsTile(const FFoliageTile& Tile) noexcept;
	[[nodiscard]] static bool HasProfile(const FFoliageCookedData& Data, const FFoliagePlacement& Placement) noexcept;

private:
	static void WriteProfile(const FFoliageProfile& Profile, FFoliageByteWriter& Writer);
	static void WriteInstance(const FFoliagePlacement& Placement, FFoliageByteWriter& Writer);
	static void WriteTile(const FFoliageTile& Tile, FFoliageByteWriter& Writer);
	static constexpr std::uint32_t LoadedFlag = 1u;
	static constexpr std::uint32_t RegionalFlag = 2u;
};
}
