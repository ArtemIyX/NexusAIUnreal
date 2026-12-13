#include "Hfsm/Data/Structs/HfsmPreparation.h"
#include "Hfsm/HfsmProgram.h"
#include "Hfsm/HfsmInstance.h"
#include "Data/Structs/HfsmStateLookup.h"
#include <algorithm>
#include <limits>

namespace Nexus::HFSM
{
namespace HfsmPreparationDetail
{
template<class T> bool Charge(std::size_t Count, std::size_t& Bytes, std::size_t& Allocations) noexcept
{
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Count > RuntimeSupport::FBuffer<T>::max_size() || Count > (Maximum - Bytes) / sizeof(T))
	{
		return false;
	}
	Bytes += Count * sizeof(T);
	Allocations += Count != 0;
	return true;
}
}
FHfsmDiagnostic FHfsmProgram::MeasurePreparation(const FHfsmProgramDefinition& Definition,
	const FHfsmPreparationLimits& Limits, FHfsmPreparationCapacity& Out) noexcept
{
	if (!Limits.MaxPreparedBytes || !Limits.MaxColdPeakBytes
		|| Limits.MaxStates > FHfsmLimits::InvalidId || Limits.MaxBindings > FHfsmLimits::InvalidId
		|| Limits.MaxTasks > FHfsmLimits::InvalidId || Limits.MaxGuards > FHfsmLimits::InvalidId
		|| Limits.MaxTransitions > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::InvalidSettings};
	}
	const std::array Counts{Definition.States.size(), Definition.Bindings.size(), Definition.Tasks.size(),
		Definition.Guards.size(), Definition.Transitions.size()};
	const std::array Ceilings{Limits.MaxStates, Limits.MaxBindings, Limits.MaxTasks, Limits.MaxGuards, Limits.MaxTransitions};
	const std::array Tables{EHfsmTable::States, EHfsmTable::Bindings, EHfsmTable::Tasks, EHfsmTable::Guards, EHfsmTable::Transitions};
	for (std::size_t Index = 0; Index < Counts.size(); ++Index)
	{
		if (Counts[Index] > FHfsmLimits::InvalidId)
		{
			return {EHfsmValidationError::TableTooLarge, Tables[Index]};
		}
		if (Counts[Index] > Ceilings[Index])
		{
			return {EHfsmValidationError::CapacityExceeded, Tables[Index]};
		}
	}
	FHfsmPreparationCapacity Candidate;
	Candidate.ReservedBytes = sizeof(FHfsmProgram);
	using HfsmPreparationDetail::Charge;
	if (!Charge<FHfsmState>(Counts[0], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmTaskBinding>(Counts[1], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmTask>(Counts[2], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmGuard>(Counts[3], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmTransition>(Counts[4], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmStateLookup>(Counts[0], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmTransitionId>(Counts[4], Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !Charge<std::uint8_t>(Counts[1], Candidate.ColdScratchBytes, Candidate.AllocationCount)
		|| !Charge<FHfsmStateId>(Counts[0], Candidate.ColdScratchBytes, Candidate.AllocationCount))
	{
		return {EHfsmValidationError::CapacityExceeded};
	}
	const auto Heap = Candidate.ReservedBytes - sizeof(FHfsmProgram);
	const auto Maximum = static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)());
	if (Candidate.ColdScratchBytes > Maximum - Heap)
	{
		return {EHfsmValidationError::CapacityExceeded};
	}
	Candidate.ColdPeakBytes = Heap + Candidate.ColdScratchBytes;
	if (Candidate.ReservedBytes > Limits.MaxPreparedBytes || Candidate.ColdPeakBytes > Limits.MaxColdPeakBytes)
	{
		return {EHfsmValidationError::CapacityExceeded};
	}
	const auto Validation = ValidateTables(Definition);
	if (Validation.Error != EHfsmValidationError::None)
	{
		return Validation;
	}
	Out = Candidate;
	return {};
}
std::size_t FHfsmProgram::GetStorageBytes() const noexcept
{
	return sizeof(FHfsmProgram) + States.capacity() * sizeof(FHfsmState) + Bindings.capacity() * sizeof(FHfsmTaskBinding)
		+ Tasks.capacity() * sizeof(FHfsmTask) + Guards.capacity() * sizeof(FHfsmGuard)
		+ Transitions.capacity() * sizeof(FHfsmTransition) + Lookup.capacity() * sizeof(FHfsmStateLookup)
		+ RankedTransitions.capacity() * sizeof(FHfsmTransitionId);
}
EHfsmStatus FHfsmInstance::MeasurePreparation(std::size_t BindingCapacity, std::size_t MaxBytes,
	FHfsmPreparationCapacity& Out) noexcept
{
	if (!MaxBytes)
	{
		return EHfsmStatus::InvalidConfiguration;
	}
	FHfsmPreparationCapacity Candidate;
	Candidate.ReservedBytes = sizeof(FHfsmInstance);
	if (BindingCapacity > FHfsmLimits::InvalidId
		|| !HfsmPreparationDetail::Charge<EHfsmTaskStatus>(BindingCapacity, Candidate.ReservedBytes, Candidate.AllocationCount)
		|| !HfsmPreparationDetail::Charge<FHfsmEventMask>(BindingCapacity, Candidate.ReservedBytes, Candidate.AllocationCount)
		|| Candidate.ReservedBytes > MaxBytes)
	{
		return EHfsmStatus::CapacityExceeded;
	}
	Candidate.ColdPeakBytes = Candidate.ReservedBytes - sizeof(FHfsmInstance);
	Out = Candidate;
	return EHfsmStatus::Ready;
}
}
