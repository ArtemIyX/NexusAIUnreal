#include "SpatialQueryServiceState.h"
#include "SpatialTrace.h"
#include <algorithm>
#include <tuple>

namespace Nexus::Spatial
{
class FSpatialQueryTickGuard
{
public:
	explicit FSpatialQueryTickGuard(bool& InFlag) noexcept : Flag(InFlag) { Flag = true; }
	~FSpatialQueryTickGuard() { Flag = false; }

private:
	bool& Flag;
};

bool FSpatialQueryServiceState::Precedes(const FSpatialQueryServiceSlot& A, const FSpatialQueryServiceSlot& B) noexcept
{
	return A.Priority == B.Priority ? std::tie(A.Requester, A.Sequence) < std::tie(B.Requester, B.Sequence)
		: A.Priority > B.Priority;
}

void FSpatialQueryServiceState::OrderActive() noexcept
{
	ActiveCount = 0;
	for (std::size_t Index = 0; Index < Slots.size(); ++Index)
	{
		const FSpatialQueryServiceSlot& Slot = Slots[Index];
		if (Slot.Requester == 0 || Slot.Status != ESpatialStatus::Pending)
		{
			continue;
		}
		std::size_t Position = ActiveCount++;
		while (Position != 0 && Precedes(Slot, Slots[Order[Position - 1]]))
		{
			Order[Position] = Order[Position - 1];
			--Position;
		}
		Order[Position] = Index;
	}
}

ESpatialStatus FSpatialQueryServiceState::Tick(const FSpatialQueryServiceBudget& Budget) noexcept
{
	NEXUS_SPATIAL_SCOPE(NexusSpatial_QueryServiceTick);
	if (bIsTicking || Budget.Admissions > Slots.size() || Budget.NavigationSearches > Slots.size()
		|| Budget.DispatchRays > FSpatialQueryServiceLimits::MaxRaysPerTick)
	{
		return ESpatialStatus::InvalidInput;
	}
	const FSpatialQueryTickGuard Guard(bIsTicking);
	Stats = {};
	OrderActive();
	RetireObsolete();
	PollGroups();
	AdvanceRetained();
	if (!bIsStopping)
	{
		Admit(Budget.Admissions);
		SearchNavigation(Budget.NavigationSearches);
		StageRays(Budget.DispatchRays);
		DispatchGroups();
	}
	return ESpatialStatus::Ready;
}

void FSpatialQueryServiceState::Advance(FSpatialQueryServiceSlot& Slot, std::size_t Rays) noexcept
{
	const FSpatialRevision Current = Slot.bIsStale ? FSpatialRevision{} : Slot.Revision;
	Slot.Status = Slot.Job.Advance(Current, Rays, Slot.Result);
}

void FSpatialQueryServiceState::RetireObsolete() noexcept
{
	for (std::size_t Index : OrderedSlots())
	{
		FSpatialQueryServiceSlot& Slot = Slots[Index];
		if (Slot.bIsStale)
		{
			Advance(Slot, 0);
		}
		else if (Slot.bIsCancelled)
		{
			Slot.Job.RequestCancel();
			Advance(Slot, 0);
		}
	}
}

void FSpatialQueryServiceState::AdvanceRetained() noexcept
{
	for (std::size_t Index : OrderedSlots())
	{
		FSpatialQueryServiceSlot& Slot = Slots[Index];
		const ESpatialQueryStage Stage = Slot.Job.GetStage();
		if (Slot.Status == ESpatialStatus::Pending && (Stage == ESpatialQueryStage::Drain || Stage == ESpatialQueryStage::Rays))
		{
			Advance(Slot, 0);
		}
	}
}

void FSpatialQueryServiceState::Admit(std::size_t Count) noexcept
{
	for (std::size_t Index : OrderedSlots())
	{
		if (Stats.Admissions == Count)
		{
			return;
		}
		FSpatialQueryServiceSlot& Slot = Slots[Index];
		if (Slot.Status == ESpatialStatus::Pending && !Slot.bIsAdmitted)
		{
			Slot.bIsAdmitted = true;
			++Stats.Admissions;
			Advance(Slot, 0);
		}
	}
}

void FSpatialQueryServiceState::StageRays(std::size_t Quota) noexcept
{
	RayGrants.fill(0);
	for (std::size_t Index : OrderedSlots())
	{
		if (Quota == 0)
		{
			return;
		}
		FSpatialQueryServiceSlot& Slot = Slots[Index];
		if (Slot.Status != ESpatialStatus::Pending || Slot.Job.GetStage() != ESpatialQueryStage::Rays)
		{
			continue;
		}
		if (Slot.Port.Count == 0)
		{
			Advance(Slot, std::min(Quota, FSpatialQueryServiceLimits::MaxRaysPerMember));
		}
		if (Slot.Port.CanDispatch())
		{
			RayGrants[Index] = std::min(Quota, Slot.Port.Count - Slot.Port.Received);
			Quota -= RayGrants[Index];
		}
	}
}
}
