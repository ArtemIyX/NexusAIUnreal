#pragma once

#include "Foliage/Data/Enums/FoliageBuildStatus.h"
#include "Foliage/Data/Structs/FoliageGridConfig.h"
#include "Foliage/Data/Structs/FoliageSnapshotInput.h"
#include "Foliage/Data/Structs/FoliageSnapshotStats.h"
#include "Foliage/FoliageApi.h"
#include <memory>

namespace Nexus::Foliage
{
class FFoliageGridMarcher;
class FFoliageSnapshotStorage;

class FFoliageSnapshot
{
public:
	~FFoliageSnapshot() = default;
	FFoliageSnapshot(const FFoliageSnapshot&) = delete;
	FFoliageSnapshot& operator=(const FFoliageSnapshot&) = delete;

	// Builds a sealed revision, leaving Output unchanged on failure.
	[[nodiscard]] static NEXUSFOLIAGE_API EFoliageBuildStatus Build(
		const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config,
		std::shared_ptr<const FFoliageSnapshot>& Output) noexcept;
	[[nodiscard]] NEXUSFOLIAGE_API FFoliageRevision GetRevision() const noexcept;
	[[nodiscard]] NEXUSFOLIAGE_API FFoliageSnapshotStats GetStats() const noexcept;

private:
	friend class FFoliageGridMarcher;
	class FAllocation;
	explicit FFoliageSnapshot(std::shared_ptr<const FFoliageSnapshotStorage> Storage) noexcept;
	std::shared_ptr<const FFoliageSnapshotStorage> Storage;
};
}
