#include "Utility/NexusUtilityAgentComponent.h"

#include "UtilityAgentState.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/NexusUtilityWorldSubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityAgent, Log, All);

UNexusUtilityAgentComponent::UNexusUtilityAgentComponent() = default;
UNexusUtilityAgentComponent::~UNexusUtilityAgentComponent() = default;

void UNexusUtilityAgentComponent::BeginPlay()
{
	Super::BeginPlay();
	using namespace Nexus::Utility;
	UNexusUtilityWorldSubsystem* WorldHost = GetWorld() ? GetWorld()->GetSubsystem<UNexusUtilityWorldSubsystem>() : nullptr;
	if (!IsValid(Profile.Get()) || !WorldHost)
	{
		UE_LOG(LogNexusUtilityAgent, Error, TEXT("%s needs a Utility profile and a game world scheduler"), *GetPathName());
		return;
	}
	FUtilityRuntimeProfileLease Revision = Profile->AcquireRevision();
	if (!Revision)
	{
		UE_LOG(LogNexusUtilityAgent, Error, TEXT("%s has no valid cooked Utility revision"), *GetPathName());
		return;
	}
	State = Nexus::RuntimeSupport::TryMakeShared<FUtilityAgentState>();
	if (!State || !State->Start(*Revision, HfsmBindings) || !WorldHost->RegisterAgent(*this))
	{
		UE_LOG(LogNexusUtilityAgent, Error, TEXT("%s failed to register a bounded Utility agent"), *GetPathName());
		if (State)
		{
			State->Hfsm.Stop();
			State.reset();
		}
		return;
	}
	State->Active = MoveTemp(Revision);
}

void UNexusUtilityAgentComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (State)
	{
		UWorld* World = GetWorld();
		UNexusUtilityWorldSubsystem* WorldHost = World ? World->GetSubsystem<UNexusUtilityWorldSubsystem>() : nullptr;
		if (WorldHost)
		{
			WorldHost->UnregisterAgent(*this);
		}
		State->Hfsm.Stop();
		State.reset();
	}
	Super::EndPlay(EndPlayReason);
}

Nexus::Utility::FUtilityProfileError UNexusUtilityAgentComponent::SetOwnBodyFacts(
	std::span<const Nexus::Utility::FUtilityFactSample> Samples, bool bWake)
{
	using namespace Nexus::Utility;
	if (!IsInGameThread() || !State || !State->Active)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	const FUtilityRuntimeProfileLease Revision = State->SelectInputProfile(Profile.Get());
	return State->SetFacts(*Revision, Samples, bWake);
}

Nexus::Utility::FUtilityProfileError UNexusUtilityAgentComponent::PublishTargets(
	std::uint64_t Sequence, std::span<const Nexus::Utility::FUtilityTargetSample> Targets)
{
	using namespace Nexus::Utility;
	if (!IsInGameThread() || !State || !State->Active)
	{
		return {EUtilityProfileStatus::InvalidLayout};
	}
	const FUtilityRuntimeProfileLease Revision = State->SelectInputProfile(Profile.Get());
	return State->SetTargets(*Revision, Sequence, Targets);
}

void UNexusUtilityAgentComponent::WakeUtility()
{
	if (IsInGameThread() && State && State->Active)
	{
		State->bWantsWake = true;
	}
}

void UNexusUtilityAgentComponent::CompleteUtilityOption()
{
	if (IsInGameThread() && State && State->Active && GetWorld())
	{
		const UNexusUtilityWorldSubsystem* WorldHost = GetWorld()->GetSubsystem<UNexusUtilityWorldSubsystem>();
		if (WorldHost)
		{
			State->Complete(WorldHost->GetUtilityFrame().Tick);
		}
	}
}

Nexus::Utility::FUtilityAgentObservation UNexusUtilityAgentComponent::GetUtilityObservation() const
{
	return IsInGameThread() && State && State->Active ? State->Hfsm.Observation : Nexus::Utility::FUtilityAgentObservation{};
}

bool UNexusUtilityAgentComponent::HasWake(Nexus::Utility::FUtilityTick Tick) const
{
	using namespace Nexus::Utility;
	if (!State || !State->Active)
	{
		return false;
	}
	if (State->bWantsWake || State->IsTargetLost(Tick))
	{
		return true;
	}
	const FUtilityRuntimeProfileLease Preferred = IsValid(Profile.Get()) ? Profile->AcquireRevision() : FUtilityRuntimeProfileLease{};
	return Preferred && Preferred.get() != State->Active.get()
		&& Preferred->GetCooked().GetRevision() != State->UnsupportedRevision
		&& Preferred->GetCooked().GetRevision() != State->SuppressedRemovalWake
		&& !Preferred->GetCooked().FindOption(State->Hfsm.Observation.Choice.Identity.Option);
}
