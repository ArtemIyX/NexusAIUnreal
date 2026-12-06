#include "Hfsm/HfsmInstance.h"

namespace Nexus::HFSM
{
FHfsmInstance::FHfsmInstance(const std::size_t BindingCapacity)
	: Statuses(BindingCapacity, EHfsmTaskStatus::Inactive)
	, WakeMasks(BindingCapacity, 0)
{
}

FHfsmInstance::~FHfsmInstance() = default;

std::size_t FHfsmInstance::GetStorageBytes() const noexcept
{
	return sizeof(FHfsmInstance) + Statuses.capacity() * sizeof(EHfsmTaskStatus)
		 + WakeMasks.capacity() * sizeof(FHfsmEventMask);
}
}
