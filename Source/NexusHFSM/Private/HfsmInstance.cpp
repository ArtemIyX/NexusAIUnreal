#include "Hfsm/HfsmInstance.h"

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
std::size_t FHfsmInstance::GetStorageBytes() const noexcept
{
	return sizeof(FHfsmInstance) + Statuses.capacity() * sizeof(EHfsmTaskStatus)
		+ WakeMasks.capacity() * sizeof(FHfsmEventMask);
}
}
