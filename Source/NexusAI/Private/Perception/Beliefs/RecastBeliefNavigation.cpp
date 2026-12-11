#include "Perception/Beliefs/RecastBeliefNavigation.h"

#include "BeliefHostTrace.h"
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
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_ExtractRecast);
	if (!IsInGameThread() || Request.World == nullptr || Request.Revision == 0
		|| (Active && Request.Revision <= Active->Graph->Revision()))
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

RuntimeSupport::TShared<const Beliefs::IBeliefNavigation> FRecastBeliefNavigation::Acquire(
	UWorld& World, const std::uint64_t ExpectedRevision) const noexcept
{
	NEXUS_BELIEFS_HOST_SCOPE(NexusBeliefsHost_AcquireRecast);
	if (!IsInGameThread() || !Active || !Active->CanAcquire(World, ExpectedRevision))
	{
		return {};
	}
	return Active->Graph;
}
}
