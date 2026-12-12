#include "Utility/UtilityAgentKernel.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace Nexus::Utility
{
FUtilityProfileError FUtilityAgentKernel::Prepare(FUtilityRuntimeProfileLease Profile,
	std::span<const std::uint32_t> Bindings) noexcept
{
	if (!Profile)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (Bindings.size() > StableBindings.size())
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	FUtilityAgentKernel Candidate;
	if (Bindings.empty())
	{
		for (const FUtilityProfileOption& Option : Profile->GetCooked().GetOptions())
		{
			Candidate.StableBindings[Candidate.BindingCount++] = Option.HfsmStateId;
		}
	}
	else
	{
		std::ranges::copy(Bindings, Candidate.StableBindings.begin());
		Candidate.BindingCount = Bindings.size();
	}
	const std::span<std::uint32_t> Ids = std::span{Candidate.StableBindings}.first(Candidate.BindingCount);
	std::ranges::sort(Ids);
	if (Ids.empty() || Ids.front() == 0 || std::adjacent_find(Ids.begin(), Ids.end()) != Ids.end()
		|| !Candidate.CanUse(*Profile))
	{
		return {EUtilityProfileStatus::InvalidOption, Profile->GetCooked().GetSettings().Id};
	}
	Candidate.Active = std::move(Profile);
	*this = std::move(Candidate);
	return {};
}

bool FUtilityAgentKernel::Supports(std::uint32_t Binding) const noexcept
{
	return std::binary_search(StableBindings.begin(), StableBindings.begin() + BindingCount, Binding);
}
bool FUtilityAgentKernel::CanUse(const FUtilityRuntimeProfile& Profile) const noexcept
{
	for (const FUtilityProfileOption& Option : Profile.GetCooked().GetOptions())
	{
		if (!Supports(Option.HfsmStateId))
		{
			return false;
		}
	}
	return true;
}
FUtilityRuntimeProfileLease FUtilityAgentKernel::SelectInputProfile(const FUtilityRuntimeProfileLease& Preferred) const noexcept
{
	return Preferred && Preferred->GetCooked().GetRevision() != UnsupportedRevision && CanUse(*Preferred) ? Preferred : Active;
}
void FUtilityAgentKernel::Reset() noexcept { *this = FUtilityAgentKernel{}; }
void FUtilityAgentKernel::Wake() noexcept
{
	bWantsWake = true;
	SuppressedRemovalWake = 0;
}
bool FUtilityAgentKernel::IsTargetLost(FUtilityTick Tick) const noexcept
{
	const auto Key = Observation.Choice.Identity.Target;
	if (Key.Subject == 0)
	{
		return false;
	}
	for (const FRecordedTarget& Target : std::span{Targets}.first(TargetCount))
	{
		if (Target.Key == Key && Target.ValidThrough >= Tick)
		{
			return false;
		}
	}
	return true;
}
bool FUtilityAgentKernel::HasWake(FUtilityTick Tick, const FUtilityRuntimeProfileLease& Preferred) const noexcept
{
	if (!Active)
	{
		return false;
	}
	if (bWantsWake || IsTargetLost(Tick))
	{
		return true;
	}
	return Preferred && Preferred.get() != Active.get()
		&& Preferred->GetCooked().GetRevision() != UnsupportedRevision
		&& Preferred->GetCooked().GetRevision() != SuppressedRemovalWake
		&& !Preferred->GetCooked().FindOption(Observation.Choice.Identity.Option);
}
void FUtilityAgentKernel::PurgeCooldowns(FUtilityTick Tick) noexcept
{
	FUtilityIndex Retained = 0;
	for (const auto& Entry : std::span{Cooldowns}.first(CooldownCount))
	{
		if (Entry.Until > Tick && Active && Active->GetCooked().FindOption(Entry.Option))
		{
			Cooldowns[Retained++] = Entry;
		}
	}
	CooldownCount = Retained;
}
void FUtilityAgentKernel::Complete(FUtilityTick Tick) noexcept
{
	if (!Active || bCompleted)
	{
		return;
	}
	const auto* Option = Active->GetCooked().FindOption(Observation.Choice.Identity.Option);
	if (!Option)
	{
		return;
	}
	PurgeCooldowns(Tick);
	if (Option->CooldownTicks != 0 && CooldownCount < Cooldowns.size())
	{
		const auto Maximum = (std::numeric_limits<FUtilityTick>::max)();
		const auto Duration = (std::min)(Maximum - Tick, static_cast<FUtilityTick>(Option->CooldownTicks));
		Cooldowns[CooldownCount++] = {Option->Id, Tick + Duration};
	}
	bCompleted = true;
	bWantsWake = true;
}

FUtilityProfileError FUtilityAgentKernel::SetFacts(const FUtilityRuntimeProfile& Profile,
	std::span<const FUtilityFactSample> Samples, bool bWake) noexcept
{
	if (!Active)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (Samples.size() > FUtilityProfileLimits::MaxFacts)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const auto& Sample : Samples)
	{
		if (Sample.Source != EUtilityFactSource::OwnBody && Sample.Source != EUtilityFactSource::Personality)
		{
			return {EUtilityProfileStatus::InvalidFact, Sample.Id};
		}
	}
	FUtilityFactSnapshot Check;
	if (const auto Error = Profile.PrepareFacts(Samples, Check))
	{
		return Error;
	}
	const auto Schema = Profile.GetCooked().GetSchemaFingerprint();
	FProviderFrame* Frame = &Providers;
	if (Schema != Active->GetCooked().GetSchemaFingerprint())
	{
		if (!bHasPending || PendingSchema != Schema)
		{
			PendingProviders = Providers;
			PendingSchema = Schema;
			bHasPending = true;
		}
		Frame = &PendingProviders;
	}
	std::ranges::copy(Samples, Frame->Facts.begin());
	Frame->Count = Samples.size();
	if (bWake)
	{
		Wake();
	}
	return {};
}
FUtilityProfileError FUtilityAgentKernel::RecordGeneration(FUtilityTargetKey Key) noexcept
{
	for (auto& Subject : std::span{Subjects}.first(SubjectCount))
	{
		if (Subject.Subject == Key.Subject)
		{
			if (Key.Generation < Subject.Generation)
			{
				return {EUtilityProfileStatus::InvalidFact, Key.Subject};
			}
			Subject = Key;
			return {};
		}
	}
	if (SubjectCount == Subjects.size())
	{
		return {EUtilityProfileStatus::CountLimit, Key.Subject};
	}
	Subjects[SubjectCount++] = Key;
	return {};
}
FUtilityProfileError FUtilityAgentKernel::SetTargets(const FUtilityRuntimeProfile& Profile, std::uint64_t Sequence,
	std::span<const FUtilityTargetSample> Samples) noexcept
{
	if (!Active)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (Samples.size() > MaxTargetInput)
	{
		return {EUtilityProfileStatus::CountLimit};
	}
	if (Sequence <= TargetSequence)
	{
		return {EUtilityProfileStatus::InvalidFact};
	}
	FUtilityAgentKernel Candidate = *this;
	std::array<const FUtilityTargetSample*, MaxTargetInput> Ordered{};
	for (FUtilityIndex Index = 0; Index < Samples.size(); ++Index)
	{
		const auto& Target = Samples[Index];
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
		if (const auto Error = Candidate.RecordGeneration(Target.Key))
		{
			return Error;
		}
		if (Target.Facts.size() > FUtilityProfileLimits::MaxFacts)
		{
			return {EUtilityProfileStatus::CountLimit};
		}
		for (const auto& Sample : Target.Facts)
		{
			if (Sample.Source != EUtilityFactSource::SanitizedTarget)
			{
				return {EUtilityProfileStatus::InvalidFact, Sample.Id};
			}
		}
		FUtilityFactSnapshot Check;
		if (const auto Error = Profile.PrepareFacts(Target.Facts, Check))
		{
			return Error;
		}
		Ordered[Index] = &Target;
	}
	auto Selected = std::span{Ordered}.first(Samples.size());
	std::ranges::sort(Selected, [](const FUtilityTargetSample* First, const FUtilityTargetSample* Second)
	{
		return First->Priority == Second->Priority ? First->Key < Second->Key : First->Priority > Second->Priority;
	});
	Candidate.TargetCount = Selected.size();
	for (FUtilityIndex Index = 0; Index < Selected.size(); ++Index)
	{
		const auto& Source = *Selected[Index];
		auto& Target = Candidate.Targets[Index];
		Target.Key = Source.Key;
		Target.ValidThrough = Source.ValidThrough;
		Target.Count = Source.Facts.size();
		std::ranges::copy(Source.Facts, Target.Facts.begin());
	}
	Candidate.TargetSequence = Sequence;
	Candidate.Wake();
	*this = std::move(Candidate);
	return {};
}
FUtilityProfileError FUtilityAgentKernel::MakeSnapshot(const FUtilityRuntimeProfile& Profile,
	std::span<const FUtilityFactSample> Samples, FUtilityFactSnapshot& Out) noexcept
{
	std::array<FUtilityFactSample, FUtilityProfileLimits::MaxFacts> Retained{};
	FUtilityIndex Count = 0;
	for (const auto& Sample : Samples)
	{
		if (Profile.GetCooked().FindFact(Sample.Id))
		{
			Retained[Count++] = Sample;
		}
	}
	return Profile.PrepareFacts(std::span{Retained}.first(Count), Out);
}
FUtilityProfileError FUtilityAgentKernel::BuildInputs(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
	FEvaluationInputs& Out) const noexcept
{
	const auto& Frame = bHasPending && PendingSchema == Profile.GetCooked().GetSchemaFingerprint() ? PendingProviders : Providers;
	if (const auto Error = MakeSnapshot(Profile, std::span{Frame.Facts}.first(Frame.Count), Out.Agent))
	{
		return Error;
	}
	return BuildTargets(Profile, Tick, Out);
}
FUtilityProfileError FUtilityAgentKernel::BuildTargets(const FUtilityRuntimeProfile& Profile, FUtilityTick Tick,
	FEvaluationInputs& Out) const noexcept
{
	Out.bHasTargets = TargetSequence != 0;
	const bool bActiveSchema = Profile.GetCooked().GetSchemaFingerprint() == Active->GetCooked().GetSchemaFingerprint();
	std::array<const FRecordedTarget*, FUtilityRuntimeEvaluator::MaxTargets> Rejected{};
	FUtilityIndex RejectedCount = 0;
	FUtilityIndex Accepted = 0;
	for (const auto& Source : std::span{Targets}.first(TargetCount))
	{
		if (Accepted == Out.Targets.size())
		{
			break;
		}
		if (Source.ValidThrough >= Tick)
		{
			auto& Target = Out.Targets[Accepted];
			if (const auto Error = MakeSnapshot(Profile, std::span{Source.Facts}.first(Source.Count), Target.Facts))
			{
				if (!bActiveSchema)
				{
					return Error;
				}
			}
			else
			{
				Target.Key = Source.Key;
				Target.ValidThrough = Source.ValidThrough;
				Target.bHasValidFacts = true;
				++Accepted;
				continue;
			}
		}
		if (RejectedCount < Rejected.size())
		{
			Rejected[RejectedCount++] = &Source;
		}
	}
	for (FUtilityIndex Index = 0; Index < RejectedCount && Accepted < Out.Targets.size(); ++Index)
	{
		const auto& Source = *Rejected[Index];
		auto& Target = Out.Targets[Accepted++];
		Target.Key = Source.Key;
		Target.ValidThrough = Source.ValidThrough;
		Target.bHasValidFacts = false;
	}
	std::ranges::sort(std::span{Out.Targets}.first(Accepted), {}, &FUtilityRuntimeTarget::Key);
	Out.Count = Accepted;
	return {};
}
void FUtilityAgentKernel::PromoteInputs(const FUtilityRuntimeProfile& Profile) noexcept
{
	if (!bHasPending || Active.get() == &Profile)
	{
		return;
	}
	if (PendingSchema == Profile.GetCooked().GetSchemaFingerprint())
	{
		Providers = PendingProviders;
	}
	PendingProviders = {};
	PendingSchema = 0;
	bHasPending = false;
}
}
