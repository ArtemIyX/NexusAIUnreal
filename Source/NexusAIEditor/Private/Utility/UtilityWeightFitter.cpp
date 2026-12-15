#include "Utility/UtilityWeightFitter.h"
#include "UtilityFitModel.h"
#include "Utility/UtilityFixtureRunner.h"
#include "Utility/NexusUtilityProfile.h"
#include <numeric>

namespace Nexus::Utility
{
class FUtilityFitSearch
{
public:
	[[nodiscard]] static bool Find(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
		const FUtilityFitProbes& Probes, TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out, int64 StepLimit);
	[[nodiscard]] static bool TrySource(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
		TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out);

private:
	[[nodiscard]] static bool Solve(FUtilityFitModel& Model, FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
		TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out);
	[[nodiscard]] static bool TryPoint(FUtilityFitModel& Model, FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
		TConstArrayView<FUtilityFitCase> Cases, const FUtilityFitModel::FPoint& Point, double Slack, FUtilityFitResult& Out);
	[[nodiscard]] static bool TryRounded(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
		TConstArrayView<FUtilityFitCase> Cases, double Slack, FUtilityFitResult& Out);
	[[nodiscard]] static bool HasPersonality(const FUtilityCookedProfile& Source);
};

FUtilityFitResult FUtilityWeightFitter::Fit(const UNexusUtilityProfile& Profile,
	TConstArrayView<const UNexusUtilityFixtureSet*> Sets, int64 StepLimit)
{
	FUtilityFitResult Result;
	if (!IsInGameThread() || !IsValid(&Profile))
	{
		Result.Reason = EUtilityFitReason::InvalidProfile;
		return Result;
	}
	TArray<FUtilityFitCase> Cases;
	Result.Reason = FUtilityFitModel::CollectCases(Profile, Sets, Cases);
	if (Result.Reason != EUtilityFitReason::None)
	{
		if (Result.Reason == EUtilityFitReason::WorkLimit)
		{
			Result.Status = EUtilityFitStatus::Capped;
		}
		return Result;
	}
	if (StepLimit <= 0)
	{
		Result.Status = EUtilityFitStatus::Capped;
		Result.Reason = EUtilityFitReason::WorkLimit;
		return Result;
	}

	auto Evidence = RuntimeSupport::TryMakeShared<FUtilityFitEvidence>();
	if (!Evidence)
	{
		Result.Reason = EUtilityFitReason::AllocationFailure;
		return Result;
	}
	Evidence->Asset = &Profile;
	Evidence->Active = Profile.AcquireRevision();
	Result.Error = Profile.CookAuthoring(Evidence->Source);
	if (Result.Error)
	{
		Result.Reason = EUtilityFitReason::InvalidProfile;
		return Result;
	}
	FUtilityFitProbes Probes;
	Result.Error = FUtilityFitModel::CookProbes(Evidence->Source->GetCooked(), Probes);
	if (Result.Error)
	{
		Result.Reason = EUtilityFitReason::InvalidProfile;
		return Result;
	}

	FUtilityFixtureRunner Runner;
	if (!FUtilityFitSearch::Find(Runner, *Evidence, Probes, Cases, Result, FMath::Min(StepLimit, MaxSteps)))
	{
		Result.Weights.Reset();
		return Result;
	}

	for (const UNexusUtilityFixtureSet* Set : Sets)
	{
		Evidence->Sets.Add({Set, Set->SetId, Set->Fixtures});
	}
	Result.Evidence = MoveTemp(Evidence);
	Result.Status = EUtilityFitStatus::VerifiedProposal;
	Result.Reason = EUtilityFitReason::None;
	return Result;
}

bool FUtilityFitSearch::Find(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence, const FUtilityFitProbes& Probes,
	TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out, int64 StepLimit)
{
	const FUtilityCookedProfile& Source = Evidence.Source->GetCooked();
	FUtilityFitModel Model(Source, StepLimit);
	if (!Model.Build(Runner, Probes, Cases, Out))
	{
		Out.Steps = Model.GetSteps();
		return false;
	}
	if (Solve(Model, Runner, Evidence, Cases, Out))
	{
		Out.Steps = Model.GetSteps();
		return true;
	}
	Out.Steps = Model.GetSteps();
	if (Model.IsCapped())
	{
		return false;
	}

	const bool bIsWeighted = Source.GetSettings().Selection == EUtilitySelectionMode::WeightedTopN;
	if (!Model.Spend(Cases.Num()))
	{
		Out.Steps = Model.GetSteps();
		Out.Status = EUtilityFitStatus::Capped;
		Out.Reason = EUtilityFitReason::WorkLimit;
		return false;
	}
	Out.Steps = Model.GetSteps();
	if (TrySource(Runner, Evidence, Cases, Out))
	{
		return true;
	}
	if (bIsWeighted || HasPersonality(Source) || Out.Status != EUtilityFitStatus::Infeasible)
	{
		Out.Status = EUtilityFitStatus::Capped;
		Out.Reason = EUtilityFitReason::RuntimeVerification;
	}
	if (!bIsWeighted)
	{
		if (Out.Status == EUtilityFitStatus::Infeasible)
		{
			Model.ExplainConflict(Out);
			Out.Steps = Model.GetSteps();
		}
		return false;
	}

	// A second bounded search tries a top-ranked expected winner. The real seeded draw is still authoritative.
	FUtilityFitModel Ranked(Source, StepLimit - Out.Steps, true);
	FUtilityFitResult Trial;
	if (Ranked.Build(Runner, Probes, Cases, Trial) && Solve(Ranked, Runner, Evidence, Cases, Trial))
	{
		Trial.Steps = Out.Steps + Ranked.GetSteps();
		Out = MoveTemp(Trial);
		return true;
	}
	Out.Steps += Ranked.GetSteps();
	if (Ranked.IsCapped())
	{
		Out.Reason = EUtilityFitReason::WorkLimit;
	}
	return false;
}

bool FUtilityFitSearch::Solve(FUtilityFitModel& Model, FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
	TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out)
{
	FUtilityFitModel::FPoint Base;
	const bool bTightenStrict = Model.Solve(0.0, Base);
	// A search cushion helps round strict inequalities. Only necessary constraints may prove a conflict.
	if (!bTightenStrict && (Model.IsCapped() || !Model.Solve(0.0, Base, false)))
	{
		Out.Status = Model.IsCapped() ? EUtilityFitStatus::Capped : EUtilityFitStatus::Infeasible;
		Out.Reason = Model.IsCapped() ? EUtilityFitReason::WorkLimit : EUtilityFitReason::ConflictingConstraints;
		return false;
	}

	double Lower = 0.0;
	double Upper = FUtilityFitModel::MaxSlack;
	FUtilityFitModel::FPoint Best = Base;
	for (int32 Pass = 0; Model.HasObjective() && Pass < FUtilityFitModel::Refinements && !Model.IsCapped(); ++Pass)
	{
		const double Mid = std::midpoint(Lower, Upper);
		FUtilityFitModel::FPoint Trial;
		if (Model.Solve(Mid, Trial, bTightenStrict))
		{
			Lower = Mid;
			Best = Trial;
		}
		else
		{
			Upper = Mid;
		}
	}
	if (Model.IsCapped())
	{
		Out.Status = EUtilityFitStatus::Capped;
		Out.Reason = EUtilityFitReason::WorkLimit;
		return false;
	}
	if (TryPoint(Model, Runner, Evidence, Cases, Best, Lower, Out))
	{
		return true;
	}
	// The zero-slack solution retains inclusive thresholds when the optimum landed on a rounding boundary.
	if (Lower > 0.0 && TryPoint(Model, Runner, Evidence, Cases, Base, 0.0, Out))
	{
		return true;
	}
	Out.Status = EUtilityFitStatus::Capped;
	Out.Reason = Model.IsCapped() ? EUtilityFitReason::WorkLimit : EUtilityFitReason::RuntimeVerification;
	return false;
}

bool FUtilityFitSearch::TryPoint(FUtilityFitModel& Model, FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
	TConstArrayView<FUtilityFitCase> Cases, const FUtilityFitModel::FPoint& Point, double Slack, FUtilityFitResult& Out)
{
	constexpr EUtilityFitRounding Modes[]{EUtilityFitRounding::Nearest, EUtilityFitRounding::Up, EUtilityFitRounding::Down};
	for (EUtilityFitRounding Mode : Modes)
	{
		if (!Model.Spend(Cases.Num()))
		{
			return false;
		}
		Model.GetWeights(Point, Out.Weights, Mode);
		if (TryRounded(Runner, Evidence, Cases, Slack, Out))
		{
			return true;
		}
	}
	return false;
}

bool FUtilityFitSearch::TryRounded(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
	TConstArrayView<FUtilityFitCase> Cases, double Slack, FUtilityFitResult& Out)
{
	FUtilityRuntimeProfileLease Candidate;
	Out.Error = FUtilityFitModel::CookWeights(Evidence.Source->GetCooked(), Out.Weights, Candidate);
	if (Out.Error || !FUtilityFitModel::Verify(Runner, *Candidate, Cases, Out.Scenarios))
	{
		return false;
	}
	Out.ModeledMinimumLogSlack = Slack;
	Evidence.Candidate = MoveTemp(Candidate);
	return true;
}

bool FUtilityFitSearch::TrySource(FUtilityFixtureRunner& Runner, FUtilityFitEvidence& Evidence,
	TConstArrayView<FUtilityFitCase> Cases, FUtilityFitResult& Out)
{
	TArray<FUtilityFitScenario> Verified;
	if (!FUtilityFitModel::Verify(Runner, *Evidence.Source, Cases, Verified))
	{
		return false;
	}
	Out.Scenarios = MoveTemp(Verified);
	Out.Error = {};
	Out.ModeledMinimumLogSlack = 0.0;
	Out.Weights.Reset();
	for (const FUtilityProfileOption& Option : Evidence.Source->GetCooked().GetOptions())
	{
		Out.Weights.Add({Option.Id, Option.Weight, Option.Weight});
	}
	Evidence.Candidate = Evidence.Source;
	return true;
}

bool FUtilityFitSearch::HasPersonality(const FUtilityCookedProfile& Source)
{
	for (const FUtilityProfileOption& Option : Source.GetOptions())
	{
		if (Option.PersonalityFactId != 0)
		{
			return true;
		}
	}
	return false;
}
}
