#include "Hfsm/HfsmProgram.h"

#include "Data/Structs/HfsmStateLookup.h"
#include <algorithm>

namespace Nexus::HFSM
{
FHfsmDiagnostic FHfsmProgram::BuildHierarchy(
	std::span<const FHfsmState> States, std::span<FHfsmStateLookup> Lookup,
	std::span<FHfsmStateId> SeenFrom, FHfsmStateId& Root) noexcept
{
	for (FHfsmStateId StateId = 0; StateId < States.size(); ++StateId)
	{
		const FHfsmStateId Parent = States[StateId].Parent;
		if (Parent == FHfsmLimits::InvalidId)
		{
			Root = StateId;
			Lookup[StateId].Depth = 1;
		}
		else
		{
			Lookup[Parent].bHasChild = true;
		}
	}

	std::fill(SeenFrom.begin(), SeenFrom.end(), FHfsmLimits::InvalidId);
	for (FHfsmStateId StateId = 0; StateId < States.size(); ++StateId)
	{
		FHfsmStateId Node = StateId;
		std::size_t Unresolved = 0;
		while (Lookup[Node].Depth == 0)
		{
			if (SeenFrom[Node] == StateId)
			{
				return {EHfsmValidationError::HierarchyCycle, EHfsmTable::States, Node};
			}
			SeenFrom[Node] = StateId;
			++Unresolved;
			Node = States[Node].Parent;
		}

		std::size_t Depth = Lookup[Node].Depth + Unresolved;
		if (Depth > FHfsmLimits::MaxDepth)
		{
			return {EHfsmValidationError::DepthExceeded, EHfsmTable::States, StateId};
		}
		for (Node = StateId; Lookup[Node].Depth == 0; Node = States[Node].Parent)
		{
			Lookup[Node].Depth = Depth;
			--Depth;
		}
	}

	for (FHfsmStateId StateId = 0; StateId < States.size(); ++StateId)
	{
		const FHfsmState& State = States[StateId];
		const bool bHasChild = Lookup[StateId].bHasChild;
		if (bHasChild && (State.InitialChild >= States.size() || States[State.InitialChild].Parent != StateId))
		{
			return {EHfsmValidationError::InvalidInitialChild, EHfsmTable::States, StateId};
		}
		if (!bHasChild && State.InitialChild != FHfsmLimits::InvalidId)
		{
			return {EHfsmValidationError::InvalidInitialChild, EHfsmTable::States, StateId};
		}
		if (!bHasChild && State.BindingCount == 0)
		{
			return {EHfsmValidationError::LeafWithoutTasks, EHfsmTable::States, StateId};
		}
	}

	for (FHfsmStateId StateId = 0; StateId < States.size(); ++StateId)
	{
		FHfsmStateId Leaf = StateId;
		while (States[Leaf].InitialChild != FHfsmLimits::InvalidId)
		{
			Leaf = States[Leaf].InitialChild;
		}
		Lookup[StateId].InitialLeaf = Leaf;
	}
	return {};
}

void FHfsmProgram::BuildPathTransitionFlags(
	std::span<const FHfsmState> States, std::span<FHfsmStateLookup> Lookup) noexcept
{
	for (FHfsmStateId StateId = 0; StateId < States.size(); ++StateId)
	{
		FHfsmStateId Source = StateId;
		while (Source != FHfsmLimits::InvalidId && Lookup[Source].TransitionCount == 0)
		{
			Source = States[Source].Parent;
		}
		Lookup[StateId].bHasPathTransitions = Source != FHfsmLimits::InvalidId;
	}
}
}
