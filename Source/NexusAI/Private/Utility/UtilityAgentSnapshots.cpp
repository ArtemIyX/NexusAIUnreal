#include "UtilityAgentState.h"

#include "UtilityAgentEvaluationInputs.h"

#include <algorithm>
#include <utility>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityAgentState::SetFacts(const FUtilityRuntimeProfile& Profile,
	std::span<const FUtilityFactSample> Samples, bool bWake) noexcept
{
	if (Samples.size() > FUtilityProfileLimits::MaxFacts)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const FUtilityFactSample& Sample : Samples)
	{
		if (Sample.Source != EUtilityFactSource::OwnBody && Sample.Source != EUtilityFactSource::Personality)
		{
			return {EUtilityProfileStatus::InvalidFact, Sample.Id};
		}
	}
	FUtilityFactSnapshot Check;
	if (const FUtilityProfileError Error = Profile.PrepareFacts(Samples, Check))
	{
		return Error;
	}
	FUtilityAgentProviderFrame* Frame = SelectMutableFrame(Profile);
	if (!Frame)
	{
		return {EUtilityProfileStatus::AllocationFailure};
	}
	std::copy(Samples.begin(), Samples.end(), Frame->BodyFacts.begin());
	Frame->BodyCount = Samples.size();
	bWantsWake |= bWake;
	if (bWake)
	{
		SuppressedRemovalWake = 0;
	}
	return {};
}

FUtilityProfileError FUtilityAgentState::SetTargets(const FUtilityRuntimeProfile& Profile,
	std::uint64_t Sequence, std::span<const FUtilityTargetSample> Samples) noexcept
{
	if (Samples.size() > FUtilityAgentTargetFrame::MaxTargetInput)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (Sequence <= LatestTargets.Sequence)
	{
		return {EUtilityProfileStatus::InvalidFact};
	}
	FUtilityTargetGenerations CandidateGenerations = Generations;
	std::array<const FUtilityTargetSample*, FUtilityAgentTargetFrame::MaxTargetInput> Ordered;
	for (FUtilityIndex Index = 0; Index < Samples.size(); ++Index)
	{
		const FUtilityTargetSample& Target = Samples[Index];
		if (Target.Key.Subject == 0 || Target.Key.Generation == 0 || !(Target.Priority >= 0.0F && Target.Priority <= 1.0F))
		{
			return {EUtilityProfileStatus::InvalidFact, Target.Key.Subject};
		}
		for (FUtilityIndex Previous = 0; Previous < Index; ++Previous)
		{
			if (Samples[Previous].Key.Subject == Target.Key.Subject)
			{
				return {EUtilityProfileStatus::InvalidFact, Target.Key.Subject};
			}
		}
		if (const FUtilityProfileError Error = CandidateGenerations.Record(Target.Key))
		{
			return Error;
		}
		if (Target.Facts.size() > FUtilityProfileLimits::MaxFacts)
		{
			return {EUtilityProfileStatus::CountLimit};
		}
		for (const FUtilityFactSample& Sample : Target.Facts)
		{
			if (Sample.Source != EUtilityFactSource::SanitizedTarget)
			{
				return {EUtilityProfileStatus::InvalidFact, Sample.Id};
			}
		}
		FUtilityFactSnapshot Check;
		if (const FUtilityProfileError Error = Profile.PrepareFacts(Target.Facts, Check))
		{
			return Error;
		}
		Ordered[Index] = &Target;
	}
	const std::span<const FUtilityTargetSample*> Candidates = std::span{Ordered}.first(Samples.size());
	std::sort(Candidates.begin(), Candidates.end(), &HigherPriority);
	LatestTargets.Count = Candidates.size();
	for (FUtilityIndex Index = 0; Index < Candidates.size(); ++Index)
	{
		const FUtilityTargetSample& Source = *Candidates[Index];
		FUtilityAgentRecordedTarget& Target = LatestTargets.Targets[Index];
		Target.Key = Source.Key;
		Target.ValidThrough = Source.ValidThrough;
		Target.FactCount = Source.Facts.size();
		std::copy(Source.Facts.begin(), Source.Facts.end(), Target.Facts.begin());
	}
	Generations = CandidateGenerations;
	LatestTargets.Sequence = Sequence;
	bWantsWake = true;
	SuppressedRemovalWake = 0;
	return {};
}

FUtilityProfileError FUtilityAgentState::BuildInputs(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
	FUtilityAgentEvaluationInputs& Out) const noexcept
{
	const FUtilityAgentProviderFrame& Frame = SelectFrame(Profile);
	if (const FUtilityProfileError Error = MakeSnapshot(Profile, std::span{Frame.BodyFacts}.first(Frame.BodyCount), Out.Agent))
	{
		return Error;
	}
	return BuildTargets(Profile, Tick, Out);
}

FUtilityProfileError FUtilityAgentState::MakeSnapshot(const FUtilityRuntimeProfile& Profile,
	std::span<const FUtilityFactSample> Source, FUtilityFactSnapshot& Out) noexcept
{
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Retained;
	FUtilityIndex Count = 0;
	for (const FUtilityFactSample& Fact : Source)
	{
		// A revision may remove a binding while the provider still holds its last sample.
		if (Profile.GetCooked().FindFact(Fact.Id))
		{
			Retained[Count++] = Fact;
		}
	}
	return Profile.PrepareFacts(std::span{Retained}.first(Count), Out);
}

bool FUtilityAgentState::HigherPriority(const FUtilityTargetSample* First, const FUtilityTargetSample* Second) noexcept
{
	return First->Priority == Second->Priority ? First->Key < Second->Key : First->Priority > Second->Priority;
}

FUtilityAgentProviderFrame* FUtilityAgentState::SelectMutableFrame(const FUtilityRuntimeProfile& Profile) noexcept
{
	if (Active->GetCooked().GetSchemaFingerprint() == Profile.GetCooked().GetSchemaFingerprint())
	{
		return &Providers;
	}
	const std::uint64_t Schema = Profile.GetCooked().GetSchemaFingerprint();
	if (!PendingProviders || PendingSchema != Schema)
	{
		RuntimeSupport::TUnique<FUtilityAgentProviderFrame> Candidate =
			RuntimeSupport::TryMakeUnique<FUtilityAgentProviderFrame>(Providers);
		if (!Candidate)
		{
			return nullptr;
		}
		PendingProviders = std::move(Candidate);
		PendingSchema = Schema;
	}
	return PendingProviders.get();
}

const FUtilityAgentProviderFrame& FUtilityAgentState::SelectFrame(const FUtilityRuntimeProfile& Profile) const noexcept
{
	return PendingProviders && PendingSchema == Profile.GetCooked().GetSchemaFingerprint() ? *PendingProviders : Providers;
}

void FUtilityAgentState::PromoteInputs(const FUtilityRuntimeProfile& Profile) noexcept
{
	if (!PendingProviders || Active.get() == &Profile)
	{
		return;
	}
	if (PendingSchema == Profile.GetCooked().GetSchemaFingerprint())
	{
		Providers = std::move(*PendingProviders);
	}
	PendingProviders.reset();
	PendingSchema = 0;
}
}
