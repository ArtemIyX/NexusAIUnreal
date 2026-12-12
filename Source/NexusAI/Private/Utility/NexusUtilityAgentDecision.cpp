#include "Utility/NexusUtilityAgentComponent.h"

#include "UtilityAgentEvaluationInputs.h"
#include "UtilityAgentState.h"
#include "UtilityInsights.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/UtilityHostFrame.h"

#include "HAL/PlatformTime.h"

namespace Nexus::Utility
{
class FUtilityScheduledDecision
{
public:
	[[nodiscard]] static FUtilityProfileError Evaluate(FUtilityRuntimeEvaluator& Evaluator, const FUtilityAgentState& State,
		const FUtilityRuntimeProfileLease& Revision, FUtilityHostFrame& Frame, std::uint64_t AgentId, bool bMeasure,
		FUtilityRuntimeResult& Out) noexcept;
};

FUtilityProfileError FUtilityScheduledDecision::Evaluate(FUtilityRuntimeEvaluator& Evaluator, const FUtilityAgentState& State,
	const FUtilityRuntimeProfileLease& Revision, FUtilityHostFrame& Frame, std::uint64_t AgentId, bool bMeasure,
	FUtilityRuntimeResult& Out) noexcept
{
	FUtilityAgentEvaluationInputs Inputs;
	const FUtilityRuntimeProfile& Profile = *Revision;
	if (const FUtilityProfileError Error = State.BuildInputs(Profile, Frame.Tick, Inputs))
	{
		return Error;
	}

	const FUtilityAgentChoice& Current = State.Hfsm.Observation.Choice;
	const bool bSameProfile = State.Active->GetCooked().GetSettings().Id == Profile.GetCooked().GetSettings().Id;
	const FUtilityChoiceIdentity Incumbent = bSameProfile && !State.bCompleted ? Current.Identity : FUtilityChoiceIdentity{};
	const FUtilityRuntimeInput Input{.Agent = &Inputs.Agent, .Targets = Inputs.GetTargets(),
		.bHasTargetSnapshot = Inputs.bHasTargetFrame,
		.Tick = Frame.Tick, .Seed = AgentId ^ Frame.Tick, .Current = Incumbent, .Entered = Current.Entered,
		.Cooldowns = std::span{State.Cooldowns}.first(bSameProfile ? State.CooldownCount : 0)};
	NEXUSUTILITY_SCOPE(NexusUtility_EvaluateAgent);
	const std::uint64_t Before = bMeasure ? FPlatformTime::Cycles64() : 0;
	const FUtilityProfileError Error = Evaluator.Evaluate(Profile, Input, Out);
	if (bMeasure)
	{
		Frame.EvaluatorCycles += FPlatformTime::Cycles64() - Before;
	}
#if WITH_EDITOR
	if (!Error && State.Capture && !State.Capture->Profile)
	{
		State.Capture->Record(Revision, Input, Out);
	}
#endif
	return Error;
}
}

bool UNexusUtilityAgentComponent::RunUtility(Nexus::Utility::FUtilityRuntimeEvaluator& Evaluator,
	Nexus::Utility::FUtilityHostFrame& Frame, std::uint64_t AgentId, Nexus::Utility::FUtilityTick Due, bool bWoke,
	bool bMeasure)
{
	using namespace Nexus::Utility;
	if (!State || !State->Active)
	{
		return false;
	}
	State->PurgeCooldowns(Frame.Tick);
	FUtilityRuntimeProfileLease Revision = IsValid(Profile.Get()) ? Profile->AcquireRevision() : FUtilityRuntimeProfileLease{};
	if (Revision && Revision->GetCooked().GetRevision() == State->UnsupportedRevision)
	{
		Revision.reset();
	}
	if (Revision && Revision.get() != State->Active.get() && !State->CanUse(*Revision))
	{
		State->UnsupportedRevision = Revision->GetCooked().GetRevision();
		Revision.reset();
	}
	if (!Revision)
	{
		Revision = State->Active;
	}

	FUtilityRuntimeResult Result;
	FUtilityProfileError Error = FUtilityScheduledDecision::Evaluate(Evaluator, *State, Revision, Frame, AgentId, bMeasure, Result);
	if (Error && Revision.get() != State->Active.get())
	{
		// New samples, revision changes and normal cadence can all make this revision usable.
		State->SuppressedRemovalWake = Revision->GetCooked().GetRevision();
		Revision = State->Active;
		Error = FUtilityScheduledDecision::Evaluate(Evaluator, *State, Revision, Frame, AgentId, bMeasure, Result);
	}
	if (Error || !Result.Evaluation.Selection)
	{
		return false;
	}
	const FUtilityProfileOption* Option = Revision->GetCooked().FindOption(Result.Evaluation.Selection->Key.OptionId);
	if (!Option)
	{
		return false;
	}

	FUtilityAgentObservation& Record = State->Hfsm.Observation;
	const bool bSameProfile = State->Active->GetCooked().GetSettings().Id == Revision->GetCooked().GetSettings().Id;
	const bool bCompleted = State->bCompleted;
	const FUtilityChoiceIdentity Identity{Option->Id, Result.Target};
	const bool bRetainsState = bSameProfile && !bCompleted && Record.Choice.Identity == Identity
		&& Record.Choice.HfsmBinding == Option->HfsmStateId;
	const FUtilityAgentChoice Choice{Identity, Option->HfsmStateId, Revision->GetCooked().GetRevision(),
		bRetainsState ? Record.Choice.Entered : Frame.Tick};
	if (!State->Hfsm.Apply(Choice, bCompleted || !bSameProfile))
	{
		return false;
	}
	if (!bSameProfile)
	{
		State->CooldownCount = 0;
	}
	if (Revision.get() != State->Active.get())
	{
		State->SuppressedRemovalWake = 0;
		State->PromoteInputs(*Revision);
		State->Active = MoveTemp(Revision);
	}
	State->bWantsWake = false;
	State->bCompleted = false;
	Record.LastEvaluation = Frame.Tick;
	Record.FirstEligible = Due;
	Record.bLastEvaluationWoke = bWoke;
	Record.LastWakeDelay = bWoke ? Frame.Tick - Due : 0;
	++Record.EvaluationCount;
	++Frame.Evaluated;
	Frame.Candidates += static_cast<std::uint32_t>(Evaluator.GetRows().size());
	return true;
}
