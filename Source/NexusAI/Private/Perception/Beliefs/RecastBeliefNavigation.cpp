#include "Perception/Beliefs/RecastBeliefNavigation.h"

#include "BeliefAdapterTrace.h"
#include "BeliefRecastStorage.h"
#include "Perception/Beliefs/BeliefRecastRequest.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "NavigationData.h"

#include <utility>

namespace Nexus::Perception
{
FRecastBeliefNavigation::FRecastBeliefNavigation() noexcept = default;
FRecastBeliefNavigation::~FRecastBeliefNavigation() = default;

EBeliefRecastStatus FRecastBeliefNavigation::MeasurePreparation(
	const FBeliefRecastRequest& Request, std::size_t& OutBytes) noexcept
{
	std::size_t Width = 0;
	std::size_t Height = 0;
	return FBeliefRecastStorage::Measure(Request, Width, Height, OutBytes);
}

EBeliefRecastStatus FRecastBeliefNavigation::Publish(const FBeliefRecastRequest& Request) noexcept
{
	NEXUS_BELIEFS_ADAPTER_SCOPE(NexusBeliefsAdapter_ExtractRecast);
	if (!IsInGameThread() || Request.World == nullptr || Request.Key.Id == 0 || Request.Key.Revision == 0
		|| (Active && Request.Key.Revision <= Active->Snapshot->Revision()))
	{
		return EBeliefRecastStatus::InvalidInput;
	}

	std::size_t Width = 0;
	std::size_t Height = 0;
	std::size_t Bytes = 0;
	const EBeliefRecastStatus Checked = FBeliefRecastStorage::Measure(Request, Width, Height, Bytes);
	if (Checked != EBeliefRecastStatus::Ready)
	{
		return Checked;
	}

	RuntimeSupport::TUnique<FBeliefRecastStorage> Candidate = RuntimeSupport::TryMakeUnique<FBeliefRecastStorage>();
	if (!Candidate)
	{
		return EBeliefRecastStatus::AllocationFailure;
	}
	const EBeliefRecastStatus Status = Candidate->Build(Request, Width, Height);
	if (Status == EBeliefRecastStatus::Ready)
	{
		Active = std::move(Candidate);
	}
	return Status;
}

EBeliefRecastStatus FRecastBeliefNavigation::Acquire(UWorld& World, std::uint64_t ExpectedRevision,
	Beliefs::FBeliefNavigationLease& Out) const noexcept
{
	NEXUS_BELIEFS_ADAPTER_SCOPE(NexusBeliefsAdapter_AcquireRecast);
	if (!IsInGameThread() || !Active || !Active->CanAcquire(World, ExpectedRevision))
	{
		return EBeliefRecastStatus::Unknown;
	}
	Out = Active->Snapshot;
	return EBeliefRecastStatus::Ready;
}
}
