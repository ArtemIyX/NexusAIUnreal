#include "HtnDomainValidation.h"
#include "Data/Structs/HtnGraphFrame.h"
#include "Htn/Data/Structs/HtnDiagnostic.h"
#include "Htn/Data/Structs/HtnDomainDefinition.h"

#include <algorithm>
#include "NexusRuntimeSupport/FallibleBuffer.h"

namespace Nexus::HTN
{
FHtnGraphFrame FHtnDomainValidation::MakeGraphFrame(const FHtnDomainDefinition& Definition, const FHtnTaskId Compound) noexcept
{
	const FHtnMethodId Method = Definition.Compounds[Compound].FirstMethod;
	return {Compound, Method, Definition.Methods[Method].FirstSubtask};
}

bool FHtnDomainValidation::HasNextSubtask(const FHtnDomainDefinition& Definition, FHtnGraphFrame& Frame) noexcept
{
	const FHtnCompound& Compound = Definition.Compounds[Frame.Compound];
	const FHtnMethodId MethodEnd = Compound.FirstMethod + Compound.MethodCount;
	while (Frame.Method < MethodEnd)
	{
		const FHtnMethod& Method = Definition.Methods[Frame.Method];
		if (Frame.NextSubtask < Method.FirstSubtask + Method.SubtaskCount)
		{
			return true;
		}

		++Frame.Method;
		if (Frame.Method < MethodEnd)
		{
			Frame.NextSubtask = Definition.Methods[Frame.Method].FirstSubtask;
		}
	}
	return false;
}

FHtnDiagnostic FHtnDomainValidation::ValidateGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth) noexcept
{
	RuntimeSupport::FBuffer<FHtnDepth> Depths;
	RuntimeSupport::FBuffer<FHtnGraphFrame> Stack;
	if (!Depths.TryResize(Definition.Compounds.size()) || !Stack.TryResize(Definition.Compounds.size()))
	{
		return {EHtnValidationError::AllocationFailure, EHtnDomainTable::Compounds};
	}
	std::size_t StackSize = 0;

	for (FHtnTaskId Root = 0; Root < Definition.Compounds.size(); ++Root)
	{
		if (Depths[Root] != 0)
		{
			continue;
		}
		Stack[StackSize++] = MakeGraphFrame(Definition, Root);
		const FHtnDiagnostic Diagnostic = VisitGraph(Definition, MaxDepth, Depths, Stack, StackSize);
		if (Diagnostic.Error != EHtnValidationError::None)
		{
			return Diagnostic;
		}
	}
	return {};
}

FHtnDiagnostic FHtnDomainValidation::VisitGraph(const FHtnDomainDefinition& Definition, FHtnDepth& MaxDepth, std::span<FHtnDepth> Depths,
												std::span<FHtnGraphFrame> Stack, std::size_t& StackSize) noexcept
{
	// Zero denotes an unvisited node, Visiting a gray node, and a depth a completed node.
	constexpr FHtnDepth Visiting = InvalidHtnIndex;
	Depths[Stack[StackSize - 1].Compound] = Visiting;
	while (StackSize)
	{
		FHtnGraphFrame& Frame = Stack[StackSize - 1];
		if (!HasNextSubtask(Definition, Frame))
		{
			if (Frame.Depth > HtnHardMaxDepth)
			{
				return {EHtnValidationError::DepthExceeded, EHtnDomainTable::Compounds, Frame.Compound};
			}
			Depths[Frame.Compound] = Frame.Depth;
			MaxDepth = std::max(MaxDepth, Frame.Depth);
			--StackSize;
			continue;
		}

		const FHtnTaskRef& Child = Definition.Subtasks[Frame.NextSubtask];
		const FHtnDepth ChildDepth = Child.Kind == EHtnTaskKind::Primitive ? 1 : Depths[Child.Index];
		if (ChildDepth == Visiting)
		{
			return {EHtnValidationError::RecursiveCompound, EHtnDomainTable::Subtasks, Frame.NextSubtask};
		}
		if (ChildDepth == 0)
		{
			Stack[StackSize++] = MakeGraphFrame(Definition, Child.Index);
			Depths[Child.Index] = Visiting;
			continue;
		}
		Frame.Depth = std::max(Frame.Depth, ChildDepth + 1);
		++Frame.NextSubtask;
	}
	return {};
}
} // namespace Nexus::HTN
