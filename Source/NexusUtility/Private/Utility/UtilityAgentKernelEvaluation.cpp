#include "Utility/UtilityAgentKernel.h"
#include "Utility/UtilityDecisionCapture.h"

#include <limits>
#include <utility>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityAgentKernel::EvaluateRevision(FUtilityRuntimeEvaluator& Evaluator,
	const FUtilityRuntimeProfileLease& Revision, FUtilityTick Tick, std::uint64_t Seed,
	FUtilityRuntimeResult& Out, bool bExplain, FUtilityDecisionCapture* OutCapture) const noexcept
{
	const FUtilityRuntimeProfile& Profile = *Revision;
	FEvaluationInputs Inputs{};
	if (const auto Error = BuildInputs(Profile, Tick, Inputs))
	{
		return Error;
	}
	const auto& Choice = Observation.Choice;
	const bool bSameProfile = Active->GetCooked().GetSettings().Id == Profile.GetCooked().GetSettings().Id;
	const FUtilityRuntimeInput Input{.Agent = &Inputs.Agent, .Targets = std::span{Inputs.Targets}.first(Inputs.Count),
		.bHasTargetSnapshot = Inputs.bHasTargets, .Tick = Tick, .Seed = Seed,
		.Current = bSameProfile && !bCompleted ? Choice.Identity : FUtilityChoiceIdentity{},
		.Entered = Choice.Entered, .Cooldowns = std::span{Cooldowns}.first(bSameProfile ? CooldownCount : 0)};
	const auto Error = Evaluator.Evaluate(Profile, Input, Out, bExplain);
	if (!Error && OutCapture)
	{
		OutCapture->Record(Revision, Input, Out);
	}
	return Error;
}
FUtilityProfileError FUtilityAgentKernel::EvaluateCandidate(FUtilityRuntimeEvaluator& Evaluator,
	const FUtilityRuntimeProfileLease& Preferred, FUtilityTick Tick, std::uint64_t Seed,
	FUtilityTick FirstEligible, bool bWoke, FUtilityRuntimeResult& Out, bool bExplain,
	FUtilityDecisionCapture* OutCapture) noexcept
{
	PurgeCooldowns(Tick);
	auto Revision = Preferred;
	if (Revision && Revision->GetCooked().GetRevision() == UnsupportedRevision)
	{
		Revision.reset();
	}
	if (Revision && Revision.get() != Active.get() && !CanUse(*Revision))
	{
		UnsupportedRevision = Revision->GetCooked().GetRevision();
		Revision.reset();
	}
	if (!Revision)
	{
		Revision = Active;
	}
	FUtilityRuntimeResult Result;
	auto Error = EvaluateRevision(Evaluator, Revision, Tick, Seed, Result, bExplain, OutCapture);
	if (Error && Revision.get() != Active.get())
	{
		SuppressedRemovalWake = Revision->GetCooked().GetRevision();
		Revision = Active;
		Error = EvaluateRevision(Evaluator, Revision, Tick, Seed, Result, bExplain, OutCapture);
	}
	if (Error)
	{
		return Error;
	}
	if (!Result.Evaluation.Selection)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	const auto* Option = Revision->GetCooked().FindOption(Result.Evaluation.Selection->Key.OptionId);
	if (!Option || !Supports(Option->HfsmStateId))
	{
		return {EUtilityProfileStatus::InvalidOption};
	}
	const bool bSameProfile = Active->GetCooked().GetSettings().Id == Revision->GetCooked().GetSettings().Id;
	const FUtilityChoiceIdentity Identity{Option->Id, Result.Target};
	const bool bRetains = bSameProfile && !bCompleted && Observation.Choice.Identity == Identity
		&& Observation.Choice.HfsmBinding == Option->HfsmStateId;
	const FUtilityAgentChoice Choice{Identity, Option->HfsmStateId, Revision->GetCooked().GetRevision(),
		bRetains ? Observation.Choice.Entered : Tick};
	const bool bTransition = !bRetains;
	constexpr auto Maximum = (std::numeric_limits<std::uint64_t>::max)();
	if (Observation.EvaluationCount == Maximum || (bTransition && (Observation.EnterCount == Maximum
		|| (Observation.Choice.Identity.Option != 0 && Observation.ExitCount == Maximum))))
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (bTransition)
	{
		if (Observation.Choice.Identity.Option != 0)
		{
			Observation.LastExit = Observation.Choice;
			++Observation.ExitCount;
		}
		Observation.Choice = Choice;
		Observation.LastEnter = Choice;
		++Observation.EnterCount;
	}
	else
	{
		Observation.Choice = Choice;
	}
	if (!bSameProfile)
	{
		CooldownCount = 0;
	}
	if (Revision.get() != Active.get())
	{
		SuppressedRemovalWake = 0;
		PromoteInputs(*Revision);
		Active = std::move(Revision);
	}
	bWantsWake = false;
	bCompleted = false;
	Observation.LastEvaluation = Tick;
	Observation.FirstEligible = FirstEligible;
	Observation.bLastEvaluationWoke = bWoke;
	Observation.LastWakeDelay = bWoke ? Tick - FirstEligible : 0;
	++Observation.EvaluationCount;
	Out = Result;
	return {};
}
FUtilityProfileError FUtilityAgentKernel::Evaluate(FUtilityRuntimeEvaluator& Evaluator,
	const FUtilityRuntimeProfileLease& Preferred, FUtilityTick Tick, std::uint64_t Seed,
	FUtilityTick FirstEligible, bool bWoke, FUtilityRuntimeResult& Out, bool bExplain,
	FUtilityDecisionCapture* OutCapture) noexcept
{
	if (!Active)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (FirstEligible > Tick)
	{
		return {EUtilityProfileStatus::InvalidSelection};
	}
	FUtilityAgentKernel Candidate = *this;
	FUtilityRuntimeEvaluator CandidateEvaluator{};
	FUtilityDecisionCapture Capture;
	FUtilityRuntimeResult Result;
	if (const auto Error = Candidate.EvaluateCandidate(CandidateEvaluator, Preferred, Tick, Seed,
		FirstEligible, bWoke, Result, bExplain, OutCapture ? &Capture : nullptr))
	{
		return Error;
	}
	*this = std::move(Candidate);
	Evaluator = std::move(CandidateEvaluator);
	Out = Result;
	if (OutCapture)
	{
		*OutCapture = std::move(Capture);
	}
	return {};
}
}
