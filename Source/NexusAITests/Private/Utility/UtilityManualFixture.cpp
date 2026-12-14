#include "UtilityManualFixture.h"

namespace Nexus::Utility::Tests
{
namespace
{
FUtilityProfileError Detail(AIRuntime::FUtilityServiceStatus Status)
{
	if (Status.Detail)
	{
		return Status.Detail;
	}
	return Status.Status == AIRuntime::ERuntimeStatus::Ready
		? FUtilityProfileError{} : FUtilityProfileError{EUtilityProfileStatus::InvalidHeader};
}
}

FUtilityManualFixture::~FUtilityManualFixture()
{
	static_cast<void>(Instance.Stop());
}

bool FUtilityManualFixture::Start()
{
	AIRuntime::FRuntimeConfig Config;
	Config.MaxAgents = 1024;
	Config.MaxReservedBytes = 512ULL * 1024 * 1024;
	Config.Utility.bEnabled = true;
	Config.Utility.DecisionBudget = 1024;
	return Instance.Prepare(Config) == AIRuntime::ERuntimeStatus::Ready
		&& Instance.Start(Owner) == AIRuntime::ERuntimeStatus::Ready;
}

FUtilityManualAgent* FUtilityManualFixture::Spawn(UNexusUtilityProfile& Profile, bool bFar)
{
	const FUtilityRuntimeProfileLease Revision = Profile.AcquireRevision();
	if (!Revision)
	{
		return nullptr;
	}
	std::array<std::uint32_t, FUtilityProfileLimits::MaxOptions> Bindings{};
	std::size_t Count = 0;
	for (const FUtilityProfileOption& Option : Revision->GetCooked().GetOptions())
	{
		Bindings[Count++] = Option.HfsmStateId;
	}
	auto Agent = std::make_unique<FUtilityManualAgent>();
	const AIRuntime::FAgentRegistration Registration{{1, 1, 1}, Agents.size() + 1};
	if (Instance.RegisterUtilityAgent(Owner, Registration, {Revision, std::span{Bindings}.first(Count), bFar}, Agent->Registration))
	{
		return nullptr;
	}
	Agent->Fixture = this;
	Agent->Asset.Reset(&Profile);
	Agent->Submitted = Revision;
	FUtilityManualAgent* Result = Agent.get();
	Agents.push_back(std::move(Agent));
	return Result;
}

void FUtilityManualFixture::Step(int32 Count)
{
	for (int32 Index = 0; Index < Count; ++Index)
	{
		for (const auto& Agent : Agents)
		{
			Agent->RefreshProfile();
		}
		AIRuntime::FRuntimeAdvanceResult Result;
		const AIRuntime::ERuntimeStatus Status = Instance.StepTicks(Owner, 1, Result);
		if (Status != AIRuntime::ERuntimeStatus::Ready || Result.Steps != 1)
		{
			UE_LOG(LogTemp, Error, TEXT("Manual Utility step failed"));
			return;
		}
	}
}

void FUtilityManualFixture::SetDecisionBudget(std::uint32_t Budget)
{
	const auto Result = Instance.SetUtilityBudget(Owner, Budget);
	if (Result)
	{
		UE_LOG(LogTemp, Error, TEXT("Manual Utility budget change failed"));
	}
}

AIRuntime::FUtilityServiceFrame FUtilityManualFixture::GetUtilityFrame() const
{
	AIRuntime::FRuntimeObservation Observation;
	const auto Status = Instance.TryObserve(Observation);
	if (Status != AIRuntime::ERuntimeStatus::Ready)
	{
		UE_LOG(LogTemp, Error, TEXT("Manual Utility observation failed"));
		return {};
	}
	return Observation.Utility;
}

void FUtilityManualAgent::RefreshProfile()
{
	if (bRemoved || !Asset)
	{
		return;
	}
	FUtilityRuntimeProfileLease Revision = Asset->AcquireRevision();
	if (Revision.get() != Submitted.get())
	{
		static_cast<void>(Fixture->Instance.SetUtilityPreferredProfile(Fixture->Owner, Registration.Handle, Revision));
		Submitted = std::move(Revision);
	}
}

FUtilityProfileError FUtilityManualAgent::SetOwnBodyFacts(std::span<const FUtilityFactSample> Samples, bool bWake)
{
	RefreshProfile();
	return Detail(Fixture->Instance.SetUtilityFacts(Fixture->Owner, Registration.Handle, Samples, bWake));
}

FUtilityProfileError FUtilityManualAgent::PublishTargets(std::uint64_t Sequence, std::span<const FUtilityTargetSample> Targets)
{
	RefreshProfile();
	return Detail(Fixture->Instance.SetUtilityTargets(Fixture->Owner, Registration.Handle, Sequence, Targets));
}

void FUtilityManualAgent::WakeUtility()
{
	RefreshProfile();
	static_cast<void>(Fixture->Instance.WakeUtilityAgent(Fixture->Owner, Registration.Handle));
}

void FUtilityManualAgent::CompleteUtilityOption()
{
	static_cast<void>(Fixture->Instance.CompleteUtilityOption(Fixture->Owner, Registration.Handle));
}

FUtilityAgentObservation FUtilityManualAgent::GetUtilityObservation() const
{
	AIRuntime::FUtilityServiceAgentObservation Observation;
	static_cast<void>(Fixture->Instance.ReadUtilityObservation(Fixture->Owner, Registration.Handle, Observation));
	return Observation.Agent;
}

bool FUtilityManualAgent::Remove()
{
	const auto Status = Fixture->Instance.RemoveAgent(Fixture->Owner, Registration.Handle);
	bRemoved = Status == AIRuntime::ERuntimeStatus::Ready;
	return bRemoved;
}
}
