#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureRunner.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Nexus::Utility
{
bool FUtilityFitModel::Build(FUtilityFixtureRunner& Runner, const FUtilityFitProbes& Probes,
	TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out)
{
	Out.Scenarios.Reserve(Cases.Num());
	bool bAllValid = true;
	for (const FUtilityFitCase& Case : Cases)
	{
		constexpr int64 ProbesPerFixture = 3;
		if (!Spend(ProbesPerFixture))
		{
			Out.Status = EUtilityFitStatus::Capped;
			Out.Reason = EUtilityFitReason::WorkLimit;
			return false;
		}
		const FUtilityFixtureResult Scores = Runner.Run(*Probes.Unit, *Case.Fixture);
		const FUtilityFixtureResult Minimum = Runner.Run(*Probes.Minimum, *Case.Fixture);
		const FUtilityFixtureResult Maximum = Runner.Run(*Probes.Maximum, *Case.Fixture);
		ScenarioIndex = Out.Scenarios.Num();
		FUtilityFitScenario& Report = Out.Scenarios.Add_GetRef(Describe(Case, Scores));
		if (FUtilityFixtureRunner::IsInvalid(Scores.Outcome))
		{
			Report.Reason = EUtilityFitReason::InvalidFixture;
			Out.Status = EUtilityFitStatus::Invalid;
			Out.Reason = Report.Reason;
			Out.Error = Scores.Error;
			return false;
		}
		if (!FUtilityFixtureRunner::IsInvalid(Minimum.Outcome) && !FUtilityFixtureRunner::IsInvalid(Maximum.Outcome)
			&& BuildCutoffs(*Case.Fixture, Scores, Minimum, Maximum) && BuildCase(Case, Scores, Report))
		{
			continue;
		}
		if (IsCapped())
		{
			Out.Status = EUtilityFitStatus::Capped;
			Out.Reason = EUtilityFitReason::WorkLimit;
			return false;
		}
		if (Report.Reason == EUtilityFitReason::None)
		{
			Out.Status = EUtilityFitStatus::Capped;
			Out.Reason = EUtilityFitReason::RuntimeVerification;
			return false;
		}
		bAllValid = false;
		Out.Status = EUtilityFitStatus::StructuralConflict;
		Out.Reason = Report.Reason;
	}
	return bAllValid;
}

bool FUtilityFitModel::BuildCase(const FUtilityFitCase& Case, const FUtilityFixtureResult& Scores, FUtilityFitScenario& Out)
{
	const FNexusUtilityDecisionFixture& Fixture = *Case.Fixture;
	if (Fixture.ExpectedWinner.OptionId != 0)
	{
		const FUtilityCandidateKey Key = ToKey(Fixture.ExpectedWinner);
		Out.Leading = Key;
		const FUtilityFixtureRow* Leader = FindRow(Scores, Key);
		if (!Qualify(Leader, Out) || !CompareWinner(Fixture, Scores, *Leader, Out))
		{
			return false;
		}
	}
	return CompareOrder(Fixture, Scores, Out);
}

const FUtilityFixtureRow* FUtilityFitModel::FindRow(const FUtilityFixtureResult& Result, FUtilityCandidateKey Key)
{
	for (const FUtilityFixtureRow& Row : Result.Rows)
	{
		if (Row.Input.Key == Key)
		{
			return &Row;
		}
	}
	return nullptr;
}

double FUtilityFitModel::GetCoefficient(const FUtilityFixtureRow& Row)
{
	return Row.Evaluation.Scores ? Row.Evaluation.Scores->Adjusted : 0.0;
}

double FUtilityFitModel::GetThreshold(const FUtilityFixtureRow& Row) const
{
	for (const FUtilityProfileBucket& Bucket : Source.GetBuckets())
	{
		if (Bucket.Rank == Row.Rank)
		{
			return Bucket.Threshold;
		}
	}
	return 0.0;
}

bool FUtilityFitModel::Qualify(const FUtilityFixtureRow* Row, FUtilityFitScenario& Out)
{
	if (!Row)
	{
		Out.Reason = EUtilityFitReason::MissingCandidate;
		return false;
	}
	Out.Leading = Row->Input.Key;
	Out.Rejection = Row->Input.Rejection;
	if (Out.Rejection != EUtilityRejection::None)
	{
		Out.Reason = Out.Rejection == EUtilityRejection::Cooldown ? EUtilityFitReason::Cooldown : EUtilityFitReason::GateOrMissingInput;
		return false;
	}
	const double Coefficient = GetCoefficient(*Row);
	if (Coefficient <= 0.0)
	{
		Out.Reason = EUtilityFitReason::ZeroCoefficient;
		return false;
	}
	const int32 Node = GetNode(Row->Input.Key.OptionId);
	if (GetMaximum(Node) == 0.0F)
	{
		Out.Reason = EUtilityFitReason::LockedZero;
		return false;
	}
	const FUtilityFitCutoff& Cutoff = GetCutoff(*Row);
	if (!Cutoff.bCanQualify)
	{
		Out.Reason = EUtilityFitReason::Threshold;
		return false;
	}
	return Add({Node, Origin, -LogWeight(Cutoff.FirstQualified)});
}

FUtilityFitEdge FUtilityFitModel::GetSuppression(const FUtilityFixtureRow& Rival) const
{
	const int32 Node = GetNode(Rival.Input.Key.OptionId);
	const float LastSuppressed = GetCutoff(Rival).LastSuppressed;
	return {Origin, Node, LogWeight(LastSuppressed), LastSuppressed > 0.0F};
}

bool FUtilityFitModel::Suppress(const FUtilityFixtureRow& Rival, FUtilityFitScenario& Out)
{
	const FUtilityFitCutoff& Cutoff = GetCutoff(Rival);
	if (Cutoff.bIsAlwaysSuppressed)
	{
		return true;
	}
	if (!Cutoff.bCanSuppress)
	{
		Out.Following = Rival.Input.Key;
		Out.Reason = EUtilityFitReason::Threshold;
		return false;
	}
	return Add(GetSuppression(Rival));
}

bool FUtilityFitModel::Compare(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival, double Ratio,
	bool bMustBeat, bool bMaySuppress, FUtilityFitScenario& Out)
{
	const int32 RivalNode = GetNode(Rival.Input.Key.OptionId);
	if (GetCutoff(Rival).bIsAlwaysSuppressed)
	{
		return true;
	}
	Out.Following = Rival.Input.Key;
	const double FixedLeader = GetCutoff(Leader).FixedQualifiedScore;
	const double FixedRival = GetCutoff(Rival).FixedQualifiedScore;
	if (FixedLeader > 0.0 && FixedRival > 0.0 && Ratio == 0.0)
	{
		const bool bOrdered = bMustBeat ? FixedLeader > FixedRival : FixedLeader >= FixedRival;
		constexpr double Impossible = -1.0;
		const double Limit = bOrdered ? std::log1p((FixedLeader - FixedRival) / FixedRival) : Impossible;
		return Add({Origin, Origin, Limit, bOrdered});
	}
	const double Difference = std::log(GetCoefficient(Leader)) - std::log(GetCoefficient(Rival)) - Ratio;
	const FUtilityFitEdge Pair{GetNode(Leader.Input.Key.OptionId), RivalNode, Difference, true, bMustBeat};
	return Add(Pair, bMaySuppress && GetCutoff(Rival).bCanSuppress
		? std::optional<FUtilityFitEdge>{GetSuppression(Rival)} : std::nullopt);
}
}
