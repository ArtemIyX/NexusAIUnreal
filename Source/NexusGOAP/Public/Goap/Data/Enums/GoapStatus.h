#pragma once

namespace Nexus::GOAP
{
enum class EGoapStatus
{
	Found,              // The entire plan was written.
	AlreadySatisfied,   // The initial state satisfies the goal with zero steps.
	NoPlanWithinLimits, // Search exhausted the alternatives within depth and cost limits.
	NodeBudgetExceeded, // Search stopped when an admissible record would exceed the node budget.
	InvalidRequest,     // Validation failed before search.
	WorkspaceTooSmall,  // A search requires capacity for the requested node budget.
	OutputTooSmall      // A plan was found. The result gives its length and cost.
};
}
