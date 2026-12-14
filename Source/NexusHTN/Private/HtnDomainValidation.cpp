#include "HtnDomainValidation.h"
#include "Htn/Data/Structs/HtnDiagnostic.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"
#include "NexusRuntimeSupport/FallibleBuffer.h"
#include <algorithm>

namespace Nexus::HTN
{
FHtnDiagnostic FHtnDomainValidation::ValidateSizes(const FHtnDomainDefinition& Definition) noexcept
{
	if (Definition.Primitives.size() > InvalidHtnIndex)
	{
		return {EHtnValidationError::TableTooLarge, EHtnDomainTable::Primitives};
	}
	if (Definition.Compounds.size() > InvalidHtnIndex)
	{
		return {EHtnValidationError::TableTooLarge, EHtnDomainTable::Compounds};
	}
	if (Definition.Methods.size() > InvalidHtnIndex)
	{
		return {EHtnValidationError::TableTooLarge, EHtnDomainTable::Methods};
	}
	if (Definition.Subtasks.size() > InvalidHtnIndex)
	{
		return {EHtnValidationError::TableTooLarge, EHtnDomainTable::Subtasks};
	}
	return {};
}

EHtnValidationError FHtnDomainValidation::ValidateCondition(const FHtnCondition& Condition, const FHtnFactMask AllowedFacts) noexcept
{
	if ((Condition.RequiredTrue & Condition.RequiredFalse) != 0)
	{
		return EHtnValidationError::ContradictoryCondition;
	}
	if (((Condition.RequiredTrue | Condition.RequiredFalse) & ~AllowedFacts) != 0)
	{
		return EHtnValidationError::UndeclaredFact;
	}
	return EHtnValidationError::None;
}

FHtnDiagnostic FHtnDomainValidation::ValidatePrimitives(const FHtnDomainDefinition& Definition) noexcept
{
	for (FHtnIndex Index = 0; Index < Definition.Primitives.size(); ++Index)
	{
		const FHtnPrimitive& Primitive = Definition.Primitives[Index];
		const EHtnValidationError ConditionError = ValidateCondition(Primitive.Condition, Definition.AllowedFacts);
		if (ConditionError != EHtnValidationError::None)
		{
			return {ConditionError, EHtnDomainTable::Primitives, Index};
		}
		if ((Primitive.Effects.SetMask & Primitive.Effects.ClearMask) != 0)
		{
			return {EHtnValidationError::OverlappingEffects, EHtnDomainTable::Primitives, Index};
		}
		if (((Primitive.Effects.SetMask | Primitive.Effects.ClearMask) & ~Definition.AllowedFacts) != 0)
		{
			return {EHtnValidationError::UndeclaredFact, EHtnDomainTable::Primitives, Index};
		}
		if (Primitive.OperatorId == InvalidHtnIndex)
		{
			return {EHtnValidationError::InvalidOperatorId, EHtnDomainTable::Primitives, Index};
		}
	}
	return {};
}

bool FHtnDomainValidation::IsRangeValid(const FHtnIndex First, const FHtnIndex Count, const std::size_t Size) noexcept
{
	return First <= Size && Count <= Size - First;
}

FHtnDiagnostic FHtnDomainValidation::ValidateMethods(const FHtnDomainDefinition& Definition, std::span<FHtnTaskId> Owners) noexcept
{
	for (FHtnTaskId Id = 0; Id < Definition.Compounds.size(); ++Id)
	{
		const FHtnCompound& Compound = Definition.Compounds[Id];
		if (Compound.MethodCount == 0)
		{
			return {EHtnValidationError::EmptyMethodRange, EHtnDomainTable::Compounds, Id};
		}
		if (!IsRangeValid(Compound.FirstMethod, Compound.MethodCount, Definition.Methods.size()))
		{
			return {EHtnValidationError::InvalidRange, EHtnDomainTable::Compounds, Id};
		}

		const FHtnMethodId End = Compound.FirstMethod + Compound.MethodCount;
		for (FHtnMethodId Method = Compound.FirstMethod; !Owners.empty() && Method < End; ++Method)
		{
			if (Owners[Method] != InvalidHtnIndex)
			{
				return {EHtnValidationError::OverlappingMethodOwnership, EHtnDomainTable::Methods, Method};
			}
			Owners[Method] = Id;
		}
	}

	for (FHtnMethodId Id = 0; Id < Definition.Methods.size(); ++Id)
	{
		if (!Owners.empty() && Owners[Id] == InvalidHtnIndex)
		{
			return {EHtnValidationError::UnownedMethod, EHtnDomainTable::Methods, Id};
		}
		const FHtnMethod& Method = Definition.Methods[Id];
		const EHtnValidationError ConditionError = ValidateCondition(Method.Condition, Definition.AllowedFacts);
		if (ConditionError != EHtnValidationError::None)
		{
			return {ConditionError, EHtnDomainTable::Methods, Id};
		}
		if (!IsRangeValid(Method.FirstSubtask, Method.SubtaskCount, Definition.Subtasks.size()))
		{
			return {EHtnValidationError::InvalidRange, EHtnDomainTable::Methods, Id};
		}
	}
	return {};
}

EHtnValidationError FHtnDomainValidation::ValidateTask(const FHtnTaskRef& Task, const std::size_t PrimitiveCount,
													   const std::size_t CompoundCount) noexcept
{
	switch (Task.Kind)
	{
	case EHtnTaskKind::Primitive:
		return Task.Index < PrimitiveCount ? EHtnValidationError::None : EHtnValidationError::InvalidTaskIndex;
	case EHtnTaskKind::Compound:
		return Task.Index < CompoundCount ? EHtnValidationError::None : EHtnValidationError::InvalidTaskIndex;
	}
	return EHtnValidationError::InvalidTaskKind;
}

FHtnDiagnostic FHtnDomainValidation::ValidateTables(const FHtnDomainDefinition& Definition) noexcept
{
	const auto Envelope = ValidateEnvelope(Definition);
	if (Envelope.Error != EHtnValidationError::None)
	{
		return Envelope;
	}
	RuntimeSupport::FBuffer<FHtnTaskId> Owners;
	if (!Owners.TryResize(Definition.Methods.size()))
	{
		return {EHtnValidationError::AllocationFailure, EHtnDomainTable::Methods};
	}
	if (!Owners.empty())
	{
		std::fill(Owners.begin(), Owners.end(), InvalidHtnIndex);
	}
	return ValidateMethods(Definition, Owners);
}
FHtnDiagnostic FHtnDomainValidation::ValidateEnvelope(const FHtnDomainDefinition& Definition) noexcept
{
	const FHtnDiagnostic Sizes = ValidateSizes(Definition);
	if (Sizes.Error != EHtnValidationError::None)
	{
		return Sizes;
	}
	const FHtnDiagnostic Primitives = ValidatePrimitives(Definition);
	if (Primitives.Error != EHtnValidationError::None)
	{
		return Primitives;
	}
	const FHtnDiagnostic Methods = ValidateMethods(Definition, {});
	if (Methods.Error != EHtnValidationError::None)
	{
		return Methods;
	}

	for (FHtnIndex Index = 0; Index < Definition.Subtasks.size(); ++Index)
	{
		const EHtnValidationError Error =
			ValidateTask(Definition.Subtasks[Index], Definition.Primitives.size(), Definition.Compounds.size());
		if (Error != EHtnValidationError::None)
		{
			return {Error, EHtnDomainTable::Subtasks, Index};
		}
	}
	return {};
}
} // namespace Nexus::HTN