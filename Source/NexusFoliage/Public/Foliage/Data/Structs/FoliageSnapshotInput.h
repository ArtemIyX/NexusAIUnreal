#pragma once

#include "Foliage/Data/Structs/FoliageCookedData.h"
#include "Foliage/Data/Structs/FoliageEnvironment.h"
#include "Foliage/Data/Structs/FoliagePlacement.h"
#include "Foliage/Data/Structs/FoliageProfile.h"
#include "Foliage/Data/Structs/FoliageTile.h"
#include <span>

namespace Nexus::Foliage
{
struct FFoliageSnapshotInput
{
	FFoliageRevision Revision = 0;
	std::span<const FFoliageProfile> Profiles{};
	std::span<const FFoliagePlacement> Placements{};
	std::span<const FFoliageTile> Tiles{};
	FFoliageEnvironment Environment{};
	std::optional<double> DefaultRegionalSigma{};
	std::optional<FFoliageGridLayout> SourceLayout{};

	[[nodiscard]] static FFoliageSnapshotInput FromCooked(
		const FFoliageCookedData& Data, const FFoliageRevision Revision) noexcept
	{
		return {Revision, Data.Profiles, Data.Placements, Data.Tiles, {}, {}, Data.Layout};
	}
};
}
