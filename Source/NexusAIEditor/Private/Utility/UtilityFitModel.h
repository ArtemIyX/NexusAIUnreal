#pragma once

#include "UtilityFitCutoff.h"
#include "UtilityFitProbes.h"
#include "UtilityFitRounding.h"
#include "Utility/UtilityWeightFitter.h"
#include "Utility/NexusUtilityFixtureSet.h"
#include "Utility/UtilityRuntimeEvaluator.h"
#include "Containers/ArrayView.h"
#include <array>

namespace Nexus::Utility
{
class FUtilityFixtureRunner;
struct FUtilityFixtureResult;
struct FUtilityFixtureRow;

struct FUtilityFitEdge
{
	int32 From = 0;
	int32 To = 0;
	double Limit = 0.0;
	bool bUsesSlack = false;
	bool bRequiresStrictScore = false;
};

struct FUtilityFitConstraint
{
	FUtilityFitEdge Edge;
	std::optional<FUtilityFitEdge> Alternative;
	int32 ScenarioIndex = INDEX_NONE;
};

struct FUtilityFitCase
{
	int32 SetId = 0;
	const FNexusUtilityDecisionFixture* Fixture = nullptr;
};

struct FUtilityFitSetSnapshot
{
	TWeakObjectPtr<const UNexusUtilityFixtureSet> Asset;
	int32 Id = 0;
	TArray<FNexusUtilityDecisionFixture> Fixtures;
};

class FUtilityFitEvidence
{
public:
	FUtilityFitEvidence() noexcept = default;

	TWeakObjectPtr<const UNexusUtilityProfile> Asset;
	FUtilityRuntimeProfileLease Source;
	FUtilityRuntimeProfileLease Active;
	FUtilityRuntimeProfileLease Candidate;
	TArray<FUtilityFitSetSnapshot> Sets;
};

class FUtilityFitModel
{
public:
	static constexpr int32 Origin = 0;
	static constexpr int32 MaxNodes = FUtilityProfileLimits::MaxOptions + 1;
	static constexpr double StrictSearchCushion = 1.0e-12;
	static constexpr double MaxSlack = 16.0;
	static constexpr int32 Refinements = 36;
	static constexpr int32 MaxBranchDepth = 64;
	static constexpr int32 MaxConflictChecks = 16;
	static constexpr double RelaxTolerance = 1.0e-14;
	using FPoint = std::array<double, MaxNodes>;

	explicit FUtilityFitModel(const FUtilityCookedProfile& InSource, int64 InStepLimit, bool bInForceWeightedLeader = false);
	[[nodiscard]] static EUtilityFitReason CollectCases(const UNexusUtilityProfile& Profile,
		TConstArrayView<const UNexusUtilityFixtureSet*> Sets, TArray<FUtilityFitCase>& Cases);
	[[nodiscard]] static FUtilityProfileError CookProbes(const FUtilityCookedProfile& Source, FUtilityFitProbes& Out);
	[[nodiscard]] static FUtilityProfileError CookWeights(const FUtilityCookedProfile& Source,
		TConstArrayView<FUtilityFitWeight> Weights, FUtilityRuntimeProfileLease& Out, bool bUnit = false);
	[[nodiscard]] static bool Verify(FUtilityFixtureRunner& Runner, const FUtilityRuntimeProfile& Profile,
		TConstArrayView<FUtilityFitCase> Cases, TArray<FUtilityFitScenario>& Scenarios);
	[[nodiscard]] static FUtilityFitScenario Describe(const FUtilityFitCase& Case, const FUtilityFixtureResult& Result);
	static void DescribeWinnerMargin(const FUtilityFitCase& Case, const FUtilityFixtureResult& Result, FUtilityFitScenario& Out);
	[[nodiscard]] bool Build(FUtilityFixtureRunner& Runner, const FUtilityFitProbes& Probes, TConstArrayView<FUtilityFitCase> Cases,
		FUtilityFitResult& Out);
	[[nodiscard]] bool Solve(double Slack, FPoint& Out, bool bTightenStrict = true);
	void ExplainConflict(FUtilityFitResult& Out);
	void GetWeights(const FPoint& Point, TArray<FUtilityFitWeight>& Out, EUtilityFitRounding Rounding) const;
	[[nodiscard]] bool Spend(int64 Cost);
	[[nodiscard]] bool IsCapped() const { return bIsCapped; }
	[[nodiscard]] bool HasObjective() const { return bHasObjective; }
	[[nodiscard]] int64 GetSteps() const { return Steps; }

private:
	[[nodiscard]] static double LogWeight(float Weight);
	[[nodiscard]] static FUtilityCandidateKey ToKey(const FNexusUtilityFixtureChoice& Choice);
	[[nodiscard]] static const FUtilityFixtureRow* FindRow(const FUtilityFixtureResult& Result, FUtilityCandidateKey Key);
	[[nodiscard]] static double GetCoefficient(const FUtilityFixtureRow& Row);
	[[nodiscard]] static bool IsOrderEntry(const FNexusUtilityDecisionFixture& Fixture, FUtilityCandidateKey Key);
	[[nodiscard]] int32 GetNode(FUtilityOptionId OptionId) const;
	[[nodiscard]] float GetMaximum(int32 Node) const;
	[[nodiscard]] static float GetMinimum(const FUtilityCookedProfile& Profile, const FUtilityProfileOption& Option);
	[[nodiscard]] static float GetMaximum(const FUtilityProfileOption& Option);
	[[nodiscard]] bool BuildCutoffs(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Unit,
		const FUtilityFixtureResult& Minimum, const FUtilityFixtureResult& Maximum);
	[[nodiscard]] FUtilityFitCutoff ResolveCutoff(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureRow& Row,
		bool bQualifiesAtMin, bool bQualifiesAtMax);
	[[nodiscard]] float SearchCutoff(double UnitBase, double Inertia, double Threshold, float Min, float Max);
	[[nodiscard]] static bool IsQualified(const FUtilityFixtureRow& Row);
	[[nodiscard]] const FUtilityFitCutoff& GetCutoff(const FUtilityFixtureRow& Row) const;
	[[nodiscard]] bool IsEnabled(const FUtilityFitConstraint& Constraint) const;
	[[nodiscard]] double GetThreshold(const FUtilityFixtureRow& Row) const;
	[[nodiscard]] bool Add(FUtilityFitEdge Edge, std::optional<FUtilityFitEdge> Alternative = {});
	[[nodiscard]] bool Qualify(const FUtilityFixtureRow* Row, FUtilityFitScenario& Out);
	[[nodiscard]] bool CompareWinner(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Scores,
		const FUtilityFixtureRow& Leader, FUtilityFitScenario& Out);
	[[nodiscard]] bool CompareOrder(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Scores,
		FUtilityFitScenario& Out);
	[[nodiscard]] bool CompareWinnerRival(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival,
		const FUtilityFixtureRow* Incumbent, bool bIsLockedIn, bool bIsWeighted, double Switch, double Margin,
		FUtilityFitScenario& Out);
	[[nodiscard]] bool CompareAdjacent(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival,
		double Margin, FUtilityFitScenario& Out);
	[[nodiscard]] bool ComparePrefixBoundary(const FNexusUtilityDecisionFixture& Fixture,
		const FUtilityFixtureResult& Scores, const FUtilityFixtureRow& Leader, double Margin, FUtilityFitScenario& Out);
	[[nodiscard]] bool Compare(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival, double Ratio,
		bool bMustBeat, bool bMaySuppress, FUtilityFitScenario& Out);
	[[nodiscard]] bool Suppress(const FUtilityFixtureRow& Rival, FUtilityFitScenario& Out);
	[[nodiscard]] FUtilityFitEdge GetSuppression(const FUtilityFixtureRow& Rival) const;
	[[nodiscard]] bool BuildCase(const FUtilityFitCase& Case, const FUtilityFixtureResult& Scores, FUtilityFitScenario& Out);
	[[nodiscard]] bool Relax(double Slack, FPoint& Point);
	[[nodiscard]] bool Search(double Slack, FPoint& Point, int32 Depth);
	[[nodiscard]] bool SearchBranches(const FUtilityFitConstraint& Constraint, double Slack, FPoint& Point, int32 Depth);
	[[nodiscard]] bool RelaxEdge(const FUtilityFitEdge& Edge, double Slack, FPoint& Point) const;
	[[nodiscard]] bool IsSatisfied(const FUtilityFitEdge& Edge, double Slack, const FPoint& Point) const;
	[[nodiscard]] double BoundFor(const FUtilityFitEdge& Edge, double Slack, const FPoint& Point) const;

	const FUtilityCookedProfile& Source;
	TArray<FUtilityFitConstraint> Constraints;
	TArray<FUtilityFitEdge> BranchEdges;
	std::array<bool, MaxNodes> Used{};
	std::array<FUtilityFitCutoff, FUtilityRuntimeEvaluator::MaxRows> Cutoffs{};
	const FUtilityFixtureRow* FirstRow = nullptr;
	std::array<bool, FUtilityWeightFitter::MaxScenarios> DisabledScenarios{};
	int32 ScenarioIndex = INDEX_NONE;
	int64 StepLimit;
	int64 Steps = 0;
	bool bIsCapped = false;
	bool bHasObjective = false;
	bool bForceWeightedLeader = false;
	bool bShouldTightenStrict = true;
};
}
