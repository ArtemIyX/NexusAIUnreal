#include "Utility/UtilityFixtureRunner.h"

#include "UtilityFixtureInputs.h"
#include "Utility/NexusUtilityProfile.h"

namespace Nexus::Utility
{
class FUtilityFixtureIdOrder
{
public:
	[[nodiscard]] bool operator()(const FNexusUtilityDecisionFixture& First, const FNexusUtilityDecisionFixture& Second) const
	{
		return First.Id < Second.Id;
	}
};

FUtilityFixtureResult FUtilityFixtureRunner::Run(const FUtilityRuntimeProfile& Profile,
	const FNexusUtilityDecisionFixture& Fixture)
{
	const FUtilityCookedProfile& Cooked = Profile.GetCooked();
	FUtilityFixtureResult Result;
	Result.FixtureId = Fixture.Id;
	Result.ProfileId = Cooked.GetSettings().Id;
	if (!IsInGameThread() || Fixture.Id <= 0)
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidFixture;
		return Result;
	}
	if (!IsExpectationValid(Cooked, Fixture))
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidExpectation;
		return Result;
	}
	FUtilityFixtureInputs Resolved;
	Result.Outcome = BuildInputs(Profile, Fixture, Resolved, Result.Error);
	if (Result.Outcome != EUtilityFixtureOutcome::Passed)
	{
		return Result;
	}

	const FUtilityRuntimeInput Input{.Agent = &Resolved.Agent, .Targets = std::span{Resolved.TargetStorage}.first(Resolved.TargetCount),
		.bHasTargetSnapshot = Fixture.bHasTargetFrame, .Tick = static_cast<FUtilityTick>(Fixture.Tick),
		.Seed = static_cast<std::uint64_t>(Fixture.Seed), .Current = Resolved.Current,
		.Entered = static_cast<FUtilityTick>(Fixture.EnteredTick),
		.Cooldowns = std::span{Resolved.CooldownStorage}.first(Resolved.CooldownCount)};
	Result.Error = Evaluator.Evaluate(Profile, Input, Result.Decision, true);
	if (Result.Error || Evaluator.GetRows().size() != Evaluator.GetDiagnostics().size())
	{
		Result.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return Result;
	}
	CollectRows(Cooked, Result, Evaluator.GetRows(), Evaluator.GetDiagnostics());
	Result.Outcome = CheckExpectations(Fixture, Result);
	return Result;
}

FUtilityFixtureReport FUtilityFixtureRunner::RunSet(const UNexusUtilityFixtureSet& Set)
{
	FUtilityFixtureReport Report;
	Report.SetId = Set.SetId;
	if (!IsInGameThread() || Set.SetId <= 0 || Set.Fixtures.IsEmpty() || Set.Fixtures.Num() > MaxFixtures)
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidSet;
		return Report;
	}
	UNexusUtilityProfile* Asset = Set.Profile.LoadSynchronous();
	if (!IsValid(Asset))
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return Report;
	}
	FUtilityRuntimeProfileLease Profile;
	Report.Error = Asset->CookAuthoring(Profile);
	if (Report.Error || !Profile)
	{
		Report.Outcome = EUtilityFixtureOutcome::InvalidProfile;
		return Report;
	}
	Report.ProfileId = Profile->GetCooked().GetSettings().Id;
	TArray<const FNexusUtilityDecisionFixture*> Sorted;
	Sorted.Reserve(Set.Fixtures.Num());
	for (const FNexusUtilityDecisionFixture& Fixture : Set.Fixtures)
	{
		Sorted.Add(&Fixture);
	}
	Sorted.Sort(FUtilityFixtureIdOrder{});
	for (int32 Index = 1; Index < Sorted.Num(); ++Index)
	{
		if (Sorted[Index - 1]->Id == Sorted[Index]->Id)
		{
			Report.Outcome = EUtilityFixtureOutcome::InvalidSet;
			return Report;
		}
	}
	Report.Fixtures.Reserve(Sorted.Num());
	for (const FNexusUtilityDecisionFixture* Fixture : Sorted)
	{
		FUtilityFixtureResult Result = Run(*Profile, *Fixture);
		if (IsInvalid(Result.Outcome) || Report.Outcome == EUtilityFixtureOutcome::Passed)
		{
			Report.Outcome = Result.Outcome;
		}
		Report.Fixtures.Add(MoveTemp(Result));
	}
	return Report;
}
}
