#include "Goap/GoapPlanner.h"

#include "Goap/Data/Structs/GoapAction.h"
#include "GoapInsights.h"

namespace Nexus::GOAP
{
FGoapResult FGoapPlanner::Validate(
	const FGoapRequest& Request, bool& bHasUniformCost, FGoapFactMask& WrittenFacts) noexcept
{
	NEXUSGOAP_CPU_SCOPE(NexusGOAP_Validate);
	FGoapResult Result;
	const FGoapFactMask DisallowedFacts = ~Request.AllowedFacts;
	if (Request.Limits.MaxDepth > FGoapLimits::MaxSupportedDepth)
	{
		Result.ValidationReason = EGoapValidationReason::DepthOutOfRange;
	}
	else if (Request.Limits.NodeBudget < FGoapLimits::MinSupportedNodes
			 || Request.Limits.NodeBudget > FGoapLimits::MaxSupportedNodes)
	{
		Result.ValidationReason = EGoapValidationReason::NodeBudgetOutOfRange;
	}
	else if ((Request.InitialState & DisallowedFacts) != 0)
	{
		Result.ValidationReason = EGoapValidationReason::InitialStateOutsideAllowedFacts;
	}
	else if (((Request.Goal.RequiredTrue | Request.Goal.RequiredFalse) & DisallowedFacts) != 0)
	{
		Result.ValidationReason = EGoapValidationReason::GoalOutsideAllowedFacts;
	}
	else if ((Request.Goal.RequiredTrue & Request.Goal.RequiredFalse) != 0)
	{
		Result.ValidationReason = EGoapValidationReason::ConflictingGoal;
	}
	else if (Request.Actions.size() > FGoapLimits::MaxActions)
	{
		Result.ValidationReason = EGoapValidationReason::TooManyActions;
	}
	else
	{
		const FGoapActionCost FirstCost = Request.Actions.empty() ? 0 : Request.Actions.front().Cost;
		FGoapActionCost CostDifferences = 0;
		for (std::size_t Index = 0; Index < Request.Actions.size(); ++Index)
		{
			const EGoapValidationReason Reason = ValidateAction(Request, Index, WrittenFacts);
			CostDifferences |= Request.Actions[Index].Cost ^ FirstCost;
			if (Reason != EGoapValidationReason::None)
			{
				Result.ValidationReason = Reason;
				Result.InvalidActionIndex = Index;
				break;
			}
		}
		bHasUniformCost = CostDifferences == 0;
	}
	if (Result.ValidationReason != EGoapValidationReason::None)
	{
		Result.Status = EGoapStatus::InvalidRequest;
	}
	return Result;
}

EGoapValidationReason FGoapPlanner::ValidateAction(
	const FGoapRequest& Request, const std::size_t ActionIndex, FGoapFactMask& WrittenFacts) noexcept
{
	const FGoapAction& Action = Request.Actions[ActionIndex];
	const FGoapFactMask DisallowedFacts = ~Request.AllowedFacts;
	if (((Action.Precondition.RequiredTrue | Action.Precondition.RequiredFalse) & DisallowedFacts) != 0)
	{
		return EGoapValidationReason::PreconditionOutsideAllowedFacts;
	}
	if ((Action.Precondition.RequiredTrue & Action.Precondition.RequiredFalse) != 0)
	{
		return EGoapValidationReason::ConflictingPrecondition;
	}
	const FGoapFactMask EffectFacts = Action.Effect.SetMask | Action.Effect.ClearMask;
	if ((EffectFacts & DisallowedFacts) != 0)
	{
		return EGoapValidationReason::EffectOutsideAllowedFacts;
	}
	if ((Action.Effect.SetMask & Action.Effect.ClearMask) != 0)
	{
		return EGoapValidationReason::ConflictingEffect;
	}
	if (ActionIndex != 0 && Request.Actions[ActionIndex - 1].Id >= Action.Id)
	{
		return EGoapValidationReason::UnorderedActionIds;
	}
	if (Action.Cost == 0)
	{
		return EGoapValidationReason::ZeroActionCost;
	}
	WrittenFacts |= EffectFacts;
	return EGoapValidationReason::None;
}
}
