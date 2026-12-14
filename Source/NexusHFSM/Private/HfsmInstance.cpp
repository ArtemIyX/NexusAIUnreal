#include "Hfsm/HfsmInstance.h"

#include <algorithm>

namespace Nexus::HFSM
{
FHfsmInstance::FHfsmInstance() noexcept = default;
FHfsmInstance::FHfsmInstance(std::size_t BindingCapacity) noexcept
{
	static_cast<void>(Prepare(BindingCapacity));
}
FHfsmInstance::~FHfsmInstance() = default;

EHfsmStatus FHfsmInstance::Prepare(std::size_t BindingCapacity, std::size_t MaxBytes) noexcept
{
	if (Program != nullptr)
	{
		return EHfsmStatus::AlreadyRunning;
	}
	FHfsmPreparationCapacity Capacity;
	const auto Status = MeasurePreparation(BindingCapacity, MaxBytes, Capacity);
	if (Status != EHfsmStatus::Ready)
	{
		return Status;
	}
	RuntimeSupport::FBuffer<EHfsmTaskStatus> NextStatuses;
	RuntimeSupport::FBuffer<FHfsmEventMask> NextWakeMasks;
	if (!NextStatuses.TryResize(BindingCapacity) || !NextWakeMasks.TryResize(BindingCapacity))
	{
		return EHfsmStatus::AllocationFailure;
	}
	Statuses.swap(NextStatuses);
	WakeMasks.swap(NextWakeMasks);
	ActivePath.fill(FHfsmLimits::InvalidId);
	PendingCompletions.fill(EHfsmTaskStatus::Inactive);
	bHasCompleted.fill(false);
	PathSize = 0;
	ParkedEvents = 0;
	bIsParked = false;
	bHasActiveTransitions = false;
	Host = nullptr;
	return EHfsmStatus::Ready;
}
EHfsmStatus FHfsmInstance::CopyStateFrom(const FHfsmInstance& Source, void* NewHost) noexcept
{
	if (Statuses.size() < Source.Statuses.size() || WakeMasks.size() < Source.WakeMasks.size())
	{
		return EHfsmStatus::InsufficientStorage;
	}
	if (this == &Source)
	{
		Host = NewHost;
		return EHfsmStatus::Ready;
	}
	if (!Source.Statuses.empty())
	{
		std::copy(Source.Statuses.begin(), Source.Statuses.end(), Statuses.begin());
	}
	if (Statuses.size() > Source.Statuses.size())
	{
		std::fill(Statuses.begin() + Source.Statuses.size(), Statuses.end(), EHfsmTaskStatus::Inactive);
	}
	if (!Source.WakeMasks.empty())
	{
		std::copy(Source.WakeMasks.begin(), Source.WakeMasks.end(), WakeMasks.begin());
	}
	if (WakeMasks.size() > Source.WakeMasks.size())
	{
		std::fill(WakeMasks.begin() + Source.WakeMasks.size(), WakeMasks.end(), FHfsmEventMask{0});
	}
	Program = Source.Program;
	Host = NewHost;
	ActivePath = Source.ActivePath;
	PendingCompletions = Source.PendingCompletions;
	bHasCompleted = Source.bHasCompleted;
	PathSize = Source.PathSize;
	ParkedEvents = Source.ParkedEvents;
	bIsParked = Source.bIsParked;
	bHasActiveTransitions = Source.bHasActiveTransitions;
	return EHfsmStatus::Ready;
}
std::size_t FHfsmInstance::GetStorageBytes() const noexcept
{
	return sizeof(FHfsmInstance) + Statuses.capacity() * sizeof(EHfsmTaskStatus)
		+ WakeMasks.capacity() * sizeof(FHfsmEventMask);
}
}
