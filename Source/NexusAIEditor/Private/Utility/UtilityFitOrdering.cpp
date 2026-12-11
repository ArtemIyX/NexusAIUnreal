#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureRunner.h"
#include <algorithm>
#include <cmath>

namespace Nexus::Utility
{
bool FUtilityFitModel::CompareWinner(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Scores,
	const FUtilityFixtureRow& Leader, FUtilityFitScenario& Out)
{
	const FUtilityCandidateKey Current = ToKey(Fixture.Current);
	const FUtilityFixtureRow* Incumbent = FindRow(Scores, Current);
	if (Incumbent && Incumbent->Input.Target.Generation != static_cast<uint32>(Fixture.CurrentTargetGeneration))
	{
		Incumbent = nullptr;
	}
	const bool bIsLockedIn = Incumbent && Fixture.Tick - Fixture.EnteredTick
		< Source.FindOption(Incumbent->Input.Key.OptionId)->MinimumTicks;
	const bool bIsWeighted = Source.GetSettings().Selection == EUtilitySelectionMode::WeightedTopN;
	const double Switch = std::log1p(Source.GetSettings().SwitchMargin);
	const double Margin = std::log1p(Fixture.MinimumRelativeMargin);
	for (const FUtilityFixtureRow& Rival : Scores.Rows)
	{
		if (Rival.Rank > Leader.Rank)
		{
			if (!Suppress(Rival, Out))
			{
				return false;
			}
			continue;
		}
		if (Rival.Rank != Leader.Rank || Rival.Input.Key == Leader.Input.Key)
		{
			continue;
		}
		if (!CompareWinnerRival(Leader, Rival, Incumbent, bIsLockedIn, bIsWeighted, Switch, Margin, Out))
		{
			return false;
		}
	}
	return true;
}

bool FUtilityFitModel::CompareWinnerRival(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival,
	const FUtilityFixtureRow* Incumbent, bool bIsLockedIn, bool bIsWeighted, double Switch, double Margin,
	FUtilityFitScenario& Out)
{
	if (&Rival == Incumbent && bIsLockedIn)
	{
		const bool bCanSuppress = Suppress(Rival, Out);
		if (!bCanSuppress && !IsCapped())
		{
			Out.Reason = EUtilityFitReason::Commitment;
		}
		return bCanSuppress;
	}
	if (Margin > 0.0)
	{
		const double Required = &Rival == Incumbent ? std::max(Margin, Switch) : Margin;
		return Compare(Leader, Rival, Required, &Rival == Incumbent && Switch >= Margin, true, Out);
	}
	if (&Leader == Incumbent)
	{
		return bIsLockedIn || Compare(Leader, Rival, -Switch, false, true, Out);
	}
	if (&Rival == Incumbent)
	{
		return Compare(Leader, Rival, Switch, true, true, Out);
	}
	if (bIsWeighted && !bForceWeightedLeader)
	{
		const double Window = Source.GetSettings().TopWindow;
		return Window >= 1.0 || Compare(Leader, Rival, std::log1p(-Window), false, true, Out);
	}
	return Compare(Leader, Rival, 0.0, Rival.Input.Key < Leader.Input.Key, true, Out);
}

bool FUtilityFitModel::CompareOrder(const FNexusUtilityDecisionFixture& Fixture, const FUtilityFixtureResult& Scores,
	FUtilityFitScenario& Out)
{
	const double Margin = std::log1p(Fixture.MinimumRelativeMargin);
	const FUtilityFixtureRow* Last = nullptr;
	for (const FNexusUtilityFixtureChoice& Choice : Fixture.ExpectedOrder)
	{
		const FUtilityCandidateKey Key = ToKey(Choice);
		Out.Leading = Key;
		const FUtilityFixtureRow* Wanted = FindRow(Scores, Key);
		if (!Qualify(Wanted, Out))
		{
			return false;
		}
		if (Last && !CompareAdjacent(*Last, *Wanted, Margin, Out))
		{
			return false;
		}
		Last = Wanted;
	}
	return !Last || ComparePrefixBoundary(Fixture, Scores, *Last, Margin, Out);
}

bool FUtilityFitModel::CompareAdjacent(const FUtilityFixtureRow& Leader, const FUtilityFixtureRow& Rival,
	double Margin, FUtilityFitScenario& Out)
{
	Out.Leading = Leader.Input.Key;
	Out.Following = Rival.Input.Key;
	if (Leader.Rank < Rival.Rank)
	{
		Out.Reason = EUtilityFitReason::RankOrder;
		return false;
	}
	return Leader.Rank > Rival.Rank || Compare(Leader, Rival, Margin, Margin == 0.0, false, Out);
}

bool FUtilityFitModel::ComparePrefixBoundary(const FNexusUtilityDecisionFixture& Fixture,
	const FUtilityFixtureResult& Scores, const FUtilityFixtureRow& Leader, double Margin, FUtilityFitScenario& Out)
{
	Out.Leading = Leader.Input.Key;
	for (const FUtilityFixtureRow& Rival : Scores.Rows)
	{
		if (Rival.Rank < Leader.Rank || IsOrderEntry(Fixture, Rival.Input.Key))
		{
			continue;
		}
		const bool bValid = Rival.Rank > Leader.Rank ? Suppress(Rival, Out) : Compare(Leader, Rival, Margin, Margin == 0.0, true, Out);
		if (!bValid)
		{
			return false;
		}
	}
	return true;
}

bool FUtilityFitModel::IsOrderEntry(const FNexusUtilityDecisionFixture& Fixture, FUtilityCandidateKey Key)
{
	for (const FNexusUtilityFixtureChoice& Choice : Fixture.ExpectedOrder)
	{
		if (ToKey(Choice) == Key)
		{
			return true;
		}
	}
	return false;
}
}
