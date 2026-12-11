#include "Foliage/FoliageSnapshot.h"
#include "Grid/FoliageGridBuild.h"
#include "Grid/FoliageSnapshotStorage.h"
#include <utility>

namespace Nexus::Foliage
{
class FFoliageSnapshot::FAllocation final : public FFoliageSnapshot
{
public:
	FAllocation() noexcept { Storage = &Data; }

	FFoliageSnapshotStorage Data;
};

EFoliageBuildStatus FFoliageSnapshot::Build(
	const FFoliageSnapshotInput& Input, const FFoliageGridConfig& Config, FFoliageSnapshotHandle& Output) noexcept
{
	constexpr std::size_t BaseBytes = RuntimeSupport::SharedAllocationSize<FAllocation>();
	if (Config.MaxSnapshotBytes < BaseBytes)
	{
		return EFoliageBuildStatus::Capacity;
	}
	RuntimeSupport::TShared<FAllocation> Pending = RuntimeSupport::TryMakeShared<FAllocation>();
	if (!Pending)
	{
		return EFoliageBuildStatus::Capacity;
	}
	const EFoliageBuildStatus Status = FFoliageGridBuild::Populate(Input, Config, Pending->Data, BaseBytes);
	if (Status != EFoliageBuildStatus::Ready)
	{
		return Status;
	}
	Output = FFoliageSnapshotHandle(std::move(Pending));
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
