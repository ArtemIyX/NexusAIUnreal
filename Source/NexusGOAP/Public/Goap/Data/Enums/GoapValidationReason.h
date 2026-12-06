#pragma once

namespace Nexus::GOAP
{
// Validate request-level fields first, then each action in input order. Within each check, reasons follow this order.
enum class EGoapValidationReason
{
	None,
	DepthOutOfRange,
	NodeBudgetOutOfRange,
	InitialStateOutsideAllowedFacts,
	GoalOutsideAllowedFacts,
	ConflictingGoal,
	TooManyActions,
	PreconditionOutsideAllowedFacts,
	ConflictingPrecondition,
	EffectOutsideAllowedFacts,
	ConflictingEffect,
	UnorderedActionIds,
	ZeroActionCost
};
}
