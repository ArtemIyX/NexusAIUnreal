#include "UtilityFitModel.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Utility
{
FUtilityFitModel::FUtilityFitModel(const FUtilityCookedProfile& InSource, int64 InStepLimit, bool bInForceWeightedLeader)
	: Source(InSource), StepLimit(FMath::Clamp(InStepLimit, int64{0}, FUtilityWeightFitter::MaxSteps)),
	bForceWeightedLeader(bInForceWeightedLeader)
{
	for (const FUtilityProfileOption& Option : Source.GetOptions())
	{
		const int32 Node = GetNode(Option.Id);
		const float Minimum = GetMinimum(Source, Option);
		const float Maximum = GetMaximum(Option);
		Constraints.Add({{Origin, Node, LogWeight(Maximum)}});
		Constraints.Add({{Node, Origin, -LogWeight(Minimum)}});
	}
}

double FUtilityFitModel::LogWeight(float Weight)
{
	// A finite sentinel permits exact zero in a difference-constraint graph.
	constexpr double ZeroScale = 0.125;
	return std::log(Weight > 0.0F ? static_cast<double>(Weight)
		: static_cast<double>(std::numeric_limits<float>::denorm_min()) * ZeroScale);
}

int32 FUtilityFitModel::GetNode(FUtilityOptionId OptionId) const
{
	const FUtilityProfileOption* Option = Source.FindOption(OptionId);
	return Option ? 1 + static_cast<int32>(Option - Source.GetOptions().data()) : Origin;
}

float FUtilityFitModel::GetMaximum(int32 Node) const
{
	const FUtilityProfileOption& Option = Source.GetOptions()[Node - 1];
	return GetMaximum(Option);
}

void FUtilityFitModel::GetWeights(const FPoint& Point, TArray<FUtilityFitWeight>& Out, EUtilityFitRounding Rounding) const
{
	Out.Reset(static_cast<int32>(Source.GetOptions().size()));
	for (const FUtilityProfileOption& Option : Source.GetOptions())
	{
		const int32 Node = GetNode(Option.Id);
		if (Option.bIsWeightLocked || !Used[Node])
		{
			Out.Add({Option.Id, Option.Weight, Option.Weight});
			continue;
		}
		const double Ideal = std::exp(Point[Node] - Point[Origin]);
		float Candidate = static_cast<float>(Ideal);
		if (Rounding == EUtilityFitRounding::Up && Candidate > 0.0F && Candidate < Ideal)
		{
			Candidate = std::nextafter(Candidate, 1.0F);
		}
		if (Rounding == EUtilityFitRounding::Down && Candidate > Ideal)
		{
			Candidate = std::nextafter(Candidate, 0.0F);
		}
		Out.Add({Option.Id, Option.Weight, std::clamp(Candidate, Option.MinWeight, Option.MaxWeight)});
	}
}

bool FUtilityFitModel::Spend(int64 Cost)
{
	if (Cost > StepLimit - Steps)
	{
		bIsCapped = true;
		return false;
	}
	Steps += Cost;
	return true;
}

bool FUtilityFitModel::Add(FUtilityFitEdge Edge, std::optional<FUtilityFitEdge> Alternative)
{
	if (Constraints.Num() >= FUtilityWeightFitter::MaxConstraints || !Spend(1))
	{
		bIsCapped = true;
		return false;
	}
	bHasObjective |= Edge.bUsesSlack || (Alternative && Alternative->bUsesSlack);
	Used[Edge.From] = true;
	Used[Edge.To] = true;
	Constraints.Add({Edge, Alternative, ScenarioIndex});
	return true;
}

bool FUtilityFitModel::Solve(double Slack, FPoint& Out, bool bTightenStrict)
{
	bShouldTightenStrict = bTightenStrict;
	BranchEdges.Reset();
	return Search(Slack, Out, 0);
}

bool FUtilityFitModel::IsEnabled(const FUtilityFitConstraint& Constraint) const
{
	return Constraint.ScenarioIndex == INDEX_NONE || !DisabledScenarios[Constraint.ScenarioIndex];
}

void FUtilityFitModel::ExplainConflict(FUtilityFitResult& Out)
{
	// A proven infeasible superset remains the witness if the next removal cannot be decided.
	const int32 Count = Out.Scenarios.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Index == MaxConflictChecks || IsCapped())
		{
			Out.bIsConflictReductionCapped = true;
			break;
		}
		DisabledScenarios[Index] = true;
		FPoint Point;
		const bool bWasFeasible = Solve(0.0, Point, false);
		if (bWasFeasible || IsCapped())
		{
			DisabledScenarios[Index] = false;
		}
		if (IsCapped())
		{
			Out.bIsConflictReductionCapped = true;
			break;
		}
	}
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (!DisabledScenarios[Index])
		{
			Out.Scenarios[Index].bIsInConflictingSubset = true;
			Out.Scenarios[Index].Reason = EUtilityFitReason::ConflictingConstraints;
		}
	}
	DisabledScenarios.fill(false);
}

bool FUtilityFitModel::Relax(double Slack, FPoint& Point)
{
	const int32 NodeCount = 1 + static_cast<int32>(Source.GetOptions().size());
	const int64 SweepCost = Constraints.Num() + BranchEdges.Num();
	Point.fill(0.0);
	for (int32 Pass = 0; Pass < NodeCount; ++Pass)
	{
		if (!Spend(SweepCost))
		{
			return false;
		}

		bool bChanged = false;
		for (const FUtilityFitConstraint& Constraint : Constraints)
		{
			if (!Constraint.Alternative && IsEnabled(Constraint))
			{
				bChanged |= RelaxEdge(Constraint.Edge, Slack, Point);
			}
		}
		for (const FUtilityFitEdge& Edge : BranchEdges)
		{
			bChanged |= RelaxEdge(Edge, Slack, Point);
		}
		if (!bChanged)
		{
			return true;
		}
	}
	return false;
}

double FUtilityFitModel::BoundFor(const FUtilityFitEdge& Edge, double Slack, const FPoint& Point) const
{
	const double Cushion = Edge.bRequiresStrictScore && bShouldTightenStrict ? StrictSearchCushion : 0.0;
	return Point[Edge.From] + Edge.Limit - (Edge.bUsesSlack ? Slack : 0.0) - Cushion;
}

bool FUtilityFitModel::RelaxEdge(const FUtilityFitEdge& Edge, double Slack, FPoint& Point) const
{
	const double Bound = BoundFor(Edge, Slack, Point);
	if (Point[Edge.To] <= Bound + RelaxTolerance)
	{
		return false;
	}
	Point[Edge.To] = Bound;
	return true;
}

bool FUtilityFitModel::Search(double Slack, FPoint& Point, int32 Depth)
{
	if (!Relax(Slack, Point) || !Spend(Constraints.Num()))
	{
		return false;
	}
	for (const FUtilityFitConstraint& Constraint : Constraints)
	{
		if (!Constraint.Alternative || !IsEnabled(Constraint) || IsSatisfied(Constraint.Edge, Slack, Point)
			|| IsSatisfied(*Constraint.Alternative, Slack, Point))
		{
			continue;
		}
		return SearchBranches(Constraint, Slack, Point, Depth);
	}
	return true;
}

bool FUtilityFitModel::IsSatisfied(const FUtilityFitEdge& Edge, double Slack, const FPoint& Point) const
{
	return Point[Edge.To] <= BoundFor(Edge, Slack, Point) + RelaxTolerance;
}

bool FUtilityFitModel::SearchBranches(const FUtilityFitConstraint& Constraint, double Slack, FPoint& Point, int32 Depth)
{
	if (Depth == MaxBranchDepth)
	{
		bIsCapped = true;
		return false;
	}

	BranchEdges.Add(Constraint.Edge);
	const bool bFirstFeasible = Search(Slack, Point, Depth + 1);
	BranchEdges.Pop(EAllowShrinking::No);
	if (bFirstFeasible || bIsCapped)
	{
		return bFirstFeasible;
	}
	BranchEdges.Add(*Constraint.Alternative);
	const bool bSecondFeasible = Search(Slack, Point, Depth + 1);
	BranchEdges.Pop(EAllowShrinking::No);
	return bSecondFeasible;
}
}
