#include "Utility/UtilityEditorSession.h"
#include "Utility/NexusUtilityAgentComponent.h"
#include "Utility/NexusUtilityProfile.h"
#include <bit>
#include <limits>

namespace Nexus::Utility
{
class FUtilityCaptureProjection
{
public:
	static void CopySamples(const FUtilityFactSnapshot& Input, std::span<const FUtilityProfileFact> Schema,
		TArray<FNexusUtilityFixtureFact>& Out);
	[[nodiscard]] static bool CopyTargets(const FUtilityDecisionCapture& Capture, FNexusUtilityDecisionFixture& Out);
	[[nodiscard]] static bool CopyCommitment(const FUtilityDecisionCapture& Capture, FNexusUtilityDecisionFixture& Out);
};

FUtilityEditorPreview FUtilityEditorSession::Preview(const UNexusUtilityProfile& Profile,
	const FNexusUtilityDecisionFixture& Inputs, bool bAsFixture)
{
	FUtilityEditorPreview Result;
	Result.Fixture.Outcome = EUtilityFixtureOutcome::InvalidProfile;
	if (!IsInGameThread() || !IsValid(&Profile))
	{
		return Result;
	}
	const FUtilityProfileError Error = Profile.CookAuthoring(Result.Profile);
	if (Error)
	{
		Result.Fixture.Error = Error;
		return Result;
	}
	Result.Fixture = bAsFixture ? Runner.Run(*Result.Profile, Inputs) : Runner.Preview(*Result.Profile, Inputs);
	return Result;
}

bool FUtilityEditorSession::Freeze(const UNexusUtilityAgentComponent& Agent)
{
	return IsInGameThread() && IsValid(&Agent) && Agent.CopyUtilityCapture(Frozen);
}

FUtilityEditorPreview FUtilityEditorSession::Replay()
{
	if (!IsInGameThread())
	{
		FUtilityEditorPreview Invalid;
		Invalid.Fixture.Outcome = EUtilityFixtureOutcome::InvalidFixture;
		return Invalid;
	}
	return {Frozen.Profile, Runner.Replay(Frozen)};
}

bool FUtilityEditorSession::CopyFrozenInputs(FNexusUtilityDecisionFixture& Out) const
{
	if (!IsInGameThread() || !Frozen.Profile || Frozen.Tick > MAX_int64)
	{
		return false;
	}
	FNexusUtilityDecisionFixture Candidate;
	Candidate.Id = Out.Id;
	Candidate.Tick = static_cast<int64>(Frozen.Tick);
	Candidate.Seed = std::bit_cast<int64>(Frozen.Seed);
	Candidate.bHasTargetFrame = Frozen.bHasTargetFrame;
	FUtilityCaptureProjection::CopySamples(Frozen.Agent, Frozen.Profile->GetCooked().GetFacts(), Candidate.Facts);
	if (!FUtilityCaptureProjection::CopyTargets(Frozen, Candidate) || !FUtilityCaptureProjection::CopyCommitment(Frozen, Candidate))
	{
		return false;
	}
	Out = MoveTemp(Candidate);
	return true;
}

void FUtilityCaptureProjection::CopySamples(const FUtilityFactSnapshot& Input, std::span<const FUtilityProfileFact> Schema,
	TArray<FNexusUtilityFixtureFact>& Out)
{
	for (FUtilityIndex Index = 0; Index < Schema.size(); ++Index)
	{
		const std::optional<double> Value = Input.Read(Index);
		if (Value && Input.HasExplicitSample(Index))
		{
			const FUtilityProfileFact& Fact = Schema[Index];
			Out.Add({static_cast<int32>(Fact.Id), static_cast<ENexusUtilityFactType>(Fact.Type),
				static_cast<ENexusUtilityFactSource>(Fact.Source), *Value});
		}
	}
}

bool FUtilityCaptureProjection::CopyTargets(const FUtilityDecisionCapture& Capture, FNexusUtilityDecisionFixture& Out)
{
	for (const FUtilityRuntimeTarget& Target : Capture.MakeInput().Targets)
	{
		if (Target.Key.Subject > MAX_int32 || Target.Key.Generation > MAX_int32 || Target.ValidThrough > MAX_int64
			|| (!Target.bHasValidFacts && Target.ValidThrough >= Capture.Tick))
		{
			return false;
		}
		FNexusUtilityFixtureTarget& Copied = Out.Targets.AddDefaulted_GetRef();
		Copied.SubjectId = static_cast<int32>(Target.Key.Subject);
		Copied.Generation = static_cast<int32>(Target.Key.Generation);
		Copied.ValidThroughTick = static_cast<int64>(Target.ValidThrough);
		if (Target.bHasValidFacts)
		{
			CopySamples(Target.Facts, Capture.Profile->GetCooked().GetFacts(), Copied.Facts);
		}
	}
	return true;
}

bool FUtilityCaptureProjection::CopyCommitment(const FUtilityDecisionCapture& Capture, FNexusUtilityDecisionFixture& Out)
{
	const FUtilityCookedProfile& Cooked = Capture.Profile->GetCooked();
	const FUtilityProfileOption* Current = Cooked.FindOption(Capture.Current.Option);
	const bool bHasSubject = Capture.Current.Target.Subject != 0;
	// The first decision on a revision can still carry commitment from the outgoing profile.
	if (Current && bHasSubject == (Current->Target == EUtilityTargetBinding::SanitizedTarget))
	{
		if (Capture.Current.Option > MAX_int32 || Capture.Current.Target.Subject > MAX_int32
			|| Capture.Current.Target.Generation > MAX_int32 || Capture.Entered > MAX_int64)
		{
			return false;
		}
		Out.Current = {static_cast<int32>(Capture.Current.Option), static_cast<int32>(Capture.Current.Target.Subject)};
		Out.CurrentTargetGeneration = static_cast<int32>(Capture.Current.Target.Generation);
		Out.EnteredTick = static_cast<int64>(Capture.Entered);
	}
	for (const FUtilityOptionCooldown& Cooldown : Capture.MakeInput().Cooldowns)
	{
		if (!Cooked.FindOption(Cooldown.Option))
		{
			continue;
		}
		if (Cooldown.Option > MAX_int32 || Cooldown.Until > MAX_int64)
		{
			return false;
		}
		Out.Cooldowns.Add({static_cast<int32>(Cooldown.Option), static_cast<int64>(Cooldown.Until)});
	}
	return true;
}
}
