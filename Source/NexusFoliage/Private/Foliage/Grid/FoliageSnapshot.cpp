#include "Foliage/FoliageSnapshot.h"
#include "Grid/FoliageGridBuild.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <new>
#include <stdexcept>
#include <utility>

namespace Nexus::Foliage
{
class FFoliageSnapshot::FAllocation final : public FFoliageSnapshot
{
public:
	explicit FAllocation(std::shared_ptr<const FFoliageSnapshotStorage> Storage) noexcept
		: FFoliageSnapshot(std::move(Storage))
	{
	}
};

FFoliageSnapshot::FFoliageSnapshot(std::shared_ptr<const FFoliageSnapshotStorage> Storage) noexcept
	: Storage(std::move(Storage))
{
}

EFoliageBuildStatus FFoliageSnapshot::Build(const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config,
	std::shared_ptr<const FFoliageSnapshot>& Output) noexcept
{
	try
	{
		std::shared_ptr<FFoliageSnapshotStorage> Pending = std::make_shared<FFoliageSnapshotStorage>();
		const EFoliageBuildStatus Status = FFoliageGridBuild::Populate(Input, Config, *Pending);
		if (Status != EFoliageBuildStatus::Ready)
		{
			return Status;
		}
		Output = std::make_shared<FAllocation>(std::move(Pending));
	}
	catch (const std::bad_alloc&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	catch (const std::length_error&)
	{
		return EFoliageBuildStatus::Capacity;
	}
	return EFoliageBuildStatus::Ready;
}

FFoliageRevision FFoliageSnapshot::GetRevision() const noexcept
{
	return Storage->Revision;
}

FFoliageSnapshotStats FFoliageSnapshot::GetStats() const noexcept
{
	return Storage->Stats;
}
}
