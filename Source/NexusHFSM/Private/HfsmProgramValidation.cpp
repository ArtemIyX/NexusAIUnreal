#include "Hfsm/HfsmProgram.h"

namespace Nexus::HFSM
{
FHfsmDiagnostic FHfsmProgram::ValidateTables(const FHfsmProgramDefinition& Definition) noexcept
{
	if (Definition.States.size() > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::TableTooLarge, EHfsmTable::States};
	}
	if (Definition.Bindings.size() > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::TableTooLarge, EHfsmTable::Bindings};
	}
	if (Definition.Tasks.size() > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::TableTooLarge, EHfsmTable::Tasks};
	}
	if (Definition.Guards.size() > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::TableTooLarge, EHfsmTable::Guards};
	}
	if (Definition.Transitions.size() > FHfsmLimits::InvalidId)
	{
		return {EHfsmValidationError::TableTooLarge, EHfsmTable::Transitions};
	}

	const FHfsmDiagnostic States = ValidateStates(Definition);
	if (States.Error != EHfsmValidationError::None)
	{
		return States;
	}
	for (FHfsmBindingId Id = 0; Id < Definition.Bindings.size(); ++Id)
	{
		if (Definition.Bindings[Id].Task >= Definition.Tasks.size())
		{
			return {EHfsmValidationError::InvalidTask, EHfsmTable::Bindings, Id};
		}
	}
	const FHfsmDiagnostic Callbacks = ValidateCallbacks(Definition);
	if (Callbacks.Error != EHfsmValidationError::None)
	{
		return Callbacks;
	}
	return ValidateTransitions(Definition);
}

FHfsmDiagnostic FHfsmProgram::ValidateStates(const FHfsmProgramDefinition& Definition) noexcept
{
	std::size_t RootCount = 0;
	for (FHfsmStateId Id = 0; Id < Definition.States.size(); ++Id)
	{
		const FHfsmState& State = Definition.States[Id];
		if (State.Parent == FHfsmLimits::InvalidId)
		{
			++RootCount;
		}
		else if (State.Parent >= Definition.States.size())
		{
			return {EHfsmValidationError::InvalidParent, EHfsmTable::States, Id};
		}
		if (State.FirstBinding > Definition.Bindings.size()
			|| State.BindingCount > Definition.Bindings.size() - State.FirstBinding)
		{
			return {EHfsmValidationError::InvalidBindingRange, EHfsmTable::States, Id};
		}
		if (State.Completion != EHfsmCompletionPolicy::All && State.Completion != EHfsmCompletionPolicy::Any)
		{
			return {EHfsmValidationError::InvalidCompletionPolicy, EHfsmTable::States, Id};
		}
	}
	if (RootCount != 1)
	{
		return {EHfsmValidationError::InvalidRootCount, EHfsmTable::States};
	}
	return {};
}

FHfsmDiagnostic FHfsmProgram::ValidateBindings(const FHfsmProgramDefinition& Definition, std::span<std::uint8_t> Claimed) noexcept
{
	for (const FHfsmState& State : Definition.States)
	{
		const FHfsmBindingId End = State.FirstBinding + State.BindingCount;
		for (FHfsmBindingId Id = State.FirstBinding; Id < End; ++Id)
		{
			if (Claimed[Id])
			{
				return {EHfsmValidationError::DuplicateBinding, EHfsmTable::Bindings, Id};
			}
			Claimed[Id] = true;
		}
	}
	for (FHfsmBindingId Id = 0; Id < Definition.Bindings.size(); ++Id)
	{
		if (!Claimed[Id])
		{
			return {EHfsmValidationError::UnownedBinding, EHfsmTable::Bindings, Id};
		}
		if (Definition.Bindings[Id].Task >= Definition.Tasks.size())
		{
			return {EHfsmValidationError::InvalidTask, EHfsmTable::Bindings, Id};
		}
	}
	return {};
}

FHfsmDiagnostic FHfsmProgram::ValidateCallbacks(const FHfsmProgramDefinition& Definition) noexcept
{
	for (FHfsmTaskId Id = 0; Id < Definition.Tasks.size(); ++Id)
	{
		const FHfsmTask& Task = Definition.Tasks[Id];
		if (Task.Enter == nullptr || Task.Tick == nullptr || Task.Exit == nullptr)
		{
			return {EHfsmValidationError::MissingCallback, EHfsmTable::Tasks, Id};
		}
	}
	for (FHfsmGuardId Id = 0; Id < Definition.Guards.size(); ++Id)
	{
		if (Definition.Guards[Id] == nullptr)
		{
			return {EHfsmValidationError::MissingCallback, EHfsmTable::Guards, Id};
		}
	}
	return {};
}

FHfsmDiagnostic FHfsmProgram::ValidateTransitions(const FHfsmProgramDefinition& Definition) noexcept
{
	for (FHfsmTransitionId Id = 0; Id < Definition.Transitions.size(); ++Id)
	{
		const FHfsmTransition& Transition = Definition.Transitions[Id];
		if (Transition.Source >= Definition.States.size())
		{
			return {EHfsmValidationError::InvalidSource, EHfsmTable::Transitions, Id};
		}
		if (Transition.Target >= Definition.States.size())
		{
			return {EHfsmValidationError::InvalidTarget, EHfsmTable::Transitions, Id};
		}
		if (Transition.Guard != FHfsmLimits::InvalidId && Transition.Guard >= Definition.Guards.size())
		{
			return {EHfsmValidationError::InvalidGuard, EHfsmTable::Transitions, Id};
		}
		switch (Transition.Trigger)
		{
			case EHfsmTrigger::PerStep:
			case EHfsmTrigger::Event:
			case EHfsmTrigger::Success:
			case EHfsmTrigger::Failure:
			{
				break;
			}
			default:
			{
				return {EHfsmValidationError::InvalidTrigger, EHfsmTable::Transitions, Id};
			}
		}
		if ((Transition.Trigger == EHfsmTrigger::Event) != (Transition.EventMask != 0))
		{
			return {EHfsmValidationError::InvalidEventMask, EHfsmTable::Transitions, Id};
		}
	}
	return {};
}
}
