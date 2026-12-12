#include "Utility/NexusUtilityAgentComponent.h"

#include "Utility/NexusUtilityProfile.h"
#include "Utility/Profile/UtilityProfileLimits.h"
#include "Runtime/NexusAIWorldSubsystem.h"
#include "Engine/World.h"
#if !UE_BUILD_SHIPPING
#include "Runtime/UtilityPackageSmoke.h"
#endif

#include <array>

DEFINE_LOG_CATEGORY_STATIC(LogNexusUtilityAgent, Log, All);

namespace
{
bool IsAccepted(Nexus::Utility::FUtilityClientResult Result)
{
	return Result.Status == Nexus::Utility::EUtilityClientStatus::Ready
		|| Result.Status == Nexus::Utility::EUtilityClientStatus::Queued;
}
}

UNexusUtilityAgentComponent::UNexusUtilityAgentComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

UNexusUtilityAgentComponent::~UNexusUtilityAgentComponent() = default;

void UNexusUtilityAgentComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityAgent, Error, TEXT("Utility component BeginPlay requires the game-thread external client"));
		return;
	}
	UNexusAIWorldSubsystem* WorldHost = GetWorld() ? GetWorld()->GetSubsystem<UNexusAIWorldSubsystem>() : nullptr;
	Session = WorldHost ? WorldHost->GetClientSession()
		: Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession>{};
	if (!Session)
	{
		UE_LOG(LogNexusUtilityAgent, Error, TEXT("%s cannot acquire a Utility client session"), *GetPathName());
		return;
	}
	RefreshExternalInputs();
}

void UNexusUtilityAgentComponent::EndPlay(EEndPlayReason::Type EndPlayReason)
{
	if (Session && Token.Generation != 0)
	{
		RecordSubmission(Session->RequestRetire(Token));
	}
	Session.reset();
	Token = {};
	DesiredCaptureGeneration = 0;
	Mirror = {};
	bHasSubmittedProfile = false;
	SubmittedProfile = {};
	Super::EndPlay(EndPlayReason);
}

void UNexusUtilityAgentComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	RefreshExternalInputs();
	static_cast<void>(PullMirror());
}

void UNexusUtilityAgentComponent::RefreshExternalInputs()
{
	using namespace Nexus::Utility;
	if (!IsInGameThread() || !Session)
	{
		return;
	}
	const FUtilityRuntimeProfileLease Revision = IsValid(Profile.Get()) ? Profile->AcquireRevision() : FUtilityRuntimeProfileLease{};
	if (IsValid(Profile.Get()) && !Revision)
	{
		RecordSubmission({EUtilityClientStatus::InvalidInput});
		return;
	}
	const Nexus::AIRuntime::FUtilityRevisionKey Key = Revision
		? Nexus::AIRuntime::FUtilityRevisionKey{Revision->GetCooked().GetSettings().Id, Revision->GetCooked().GetRevision()}
		: Nexus::AIRuntime::FUtilityRevisionKey{};
	if (Token.Generation == 0)
	{
		if (!Revision || HfsmBindings.Num() > static_cast<int32>(FUtilityProfileLimits::MaxOptions))
		{
			RecordSubmission({EUtilityClientStatus::InvalidInput});
			return;
		}
		std::array<std::uint32_t, FUtilityProfileLimits::MaxOptions> Bindings;
		std::size_t Count = 0;
		for (int32 Binding : HfsmBindings)
		{
			if (Binding <= 0)
			{
				RecordSubmission({EUtilityClientStatus::InvalidInput});
				return;
			}
			Bindings[Count++] = static_cast<std::uint32_t>(Binding);
		}
		const auto Result = Session->TryRegister({Revision, std::span{Bindings}.first(Count), bUseFarCadence}, Token);
		RecordSubmission(Result);
		if (!IsAccepted(Result))
		{
			return;
		}
		SubmittedProfile = Key;
		bHasSubmittedProfile = true;
		bSubmittedFar = bUseFarCadence;
	}
	if (!bHasSubmittedProfile || !(SubmittedProfile == Key))
	{
		const auto Result = Session->TrySelectProfile(Token, Revision);
		RecordSubmission(Result);
		if (IsAccepted(Result))
		{
			SubmittedProfile = Key;
			bHasSubmittedProfile = true;
		}
	}
	if (bSubmittedFar != bUseFarCadence)
	{
		const auto Result = Session->TrySetFar(Token, bUseFarCadence);
		RecordSubmission(Result);
		if (IsAccepted(Result))
		{
			bSubmittedFar = bUseFarCadence;
		}
	}
}

void UNexusUtilityAgentComponent::RecordSubmission(Nexus::Utility::FUtilityClientResult Result)
{
	using namespace Nexus::Utility;
	LastSubmission = Result;
	if (IsAccepted(Result))
	{
		ReportedRejection = EUtilityClientStatus::Ready;
	}
	else if (Result.Status != ReportedRejection)
	{
		ReportedRejection = Result.Status;
		UE_LOG(LogNexusUtilityAgent, Warning, TEXT("%s rejected Utility client input: status %u"),
			*GetPathName(), static_cast<unsigned>(Result.Status));
	}
}

Nexus::Utility::FUtilityProfileError UNexusUtilityAgentComponent::SubmissionError(Nexus::Utility::FUtilityClientResult Result)
{
	using namespace Nexus::Utility;
	RecordSubmission(Result);
	if (IsAccepted(Result))
	{
		return {};
	}
	return {Result.Status == EUtilityClientStatus::Full ? EUtilityProfileStatus::CountLimit
		: Result.Status == EUtilityClientStatus::AllocationFailure ? EUtilityProfileStatus::AllocationFailure
		: EUtilityProfileStatus::InvalidLayout};
}

Nexus::Utility::FUtilityProfileError UNexusUtilityAgentComponent::SetOwnBodyFacts(
	std::span<const Nexus::Utility::FUtilityFactSample> Samples, bool bWake)
{
	using namespace Nexus::Utility;
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityAgent, Warning, TEXT("Utility facts require the game-thread external client"));
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (!Session)
	{
		return SubmissionError({EUtilityClientStatus::NotPrepared});
	}
	if (Samples.size() > FUtilityProfileLimits::MaxFacts)
	{
		RecordSubmission({EUtilityClientStatus::InvalidInput});
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const FUtilityFactSample& Sample : Samples)
	{
		if (Sample.Source != EUtilityFactSource::OwnBody && Sample.Source != EUtilityFactSource::Personality)
		{
			RecordSubmission({EUtilityClientStatus::InvalidInput});
			return {EUtilityProfileStatus::InvalidFact, Sample.Id};
		}
	}
	RefreshExternalInputs();
	return SubmissionError(Session->TrySetFacts(Token, Samples, bWake));
}

Nexus::Utility::FUtilityProfileError UNexusUtilityAgentComponent::PublishTargets(
	std::uint64_t Sequence, std::span<const Nexus::Utility::FUtilityTargetSample> Targets)
{
	using namespace Nexus::Utility;
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityAgent, Warning, TEXT("Utility targets require the game-thread external client"));
		return {EUtilityProfileStatus::InvalidLayout};
	}
	if (!Session)
	{
		return SubmissionError({EUtilityClientStatus::NotPrepared});
	}
	if (Targets.size() > Nexus::AIRuntime::UtilityProtocolMaxTargets)
	{
		RecordSubmission({EUtilityClientStatus::InvalidInput});
		return {EUtilityProfileStatus::CountLimit};
	}
	for (const FUtilityTargetSample& Target : Targets)
	{
		if (Target.Facts.size() > FUtilityProfileLimits::MaxFacts)
		{
			RecordSubmission({EUtilityClientStatus::InvalidInput});
			return {EUtilityProfileStatus::CountLimit};
		}
		for (const FUtilityFactSample& Sample : Target.Facts)
		{
			if (Sample.Source != EUtilityFactSource::SanitizedTarget)
			{
				RecordSubmission({EUtilityClientStatus::InvalidInput});
				return {EUtilityProfileStatus::InvalidFact, Sample.Id};
			}
		}
	}
	RefreshExternalInputs();
	return SubmissionError(Session->TrySetTargets(Token, Sequence, Targets));
}

void UNexusUtilityAgentComponent::WakeUtility()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityAgent, Warning, TEXT("Utility wake requires the game-thread external client"));
		return;
	}
	RecordSubmission(Session ? Session->TryWake(Token)
		: Nexus::Utility::FUtilityClientResult{Nexus::Utility::EUtilityClientStatus::NotPrepared});
}

void UNexusUtilityAgentComponent::CompleteUtilityOption()
{
	if (!IsInGameThread())
	{
		UE_LOG(LogNexusUtilityAgent, Warning, TEXT("Utility completion requires the game-thread external client"));
		return;
	}
	RecordSubmission(Session ? Session->TryComplete(Token)
		: Nexus::Utility::FUtilityClientResult{Nexus::Utility::EUtilityClientStatus::NotPrepared});
}

bool UNexusUtilityAgentComponent::PullMirror() const
{
	if (!IsInGameThread() || !Session)
	{
		return false;
	}
	Nexus::Utility::FUtilityClientMirror Candidate;
	if (Session->ReadMirror(Token, Candidate).Status != Nexus::Utility::EUtilityClientStatus::Ready)
	{
		return false;
	}
	Mirror = Candidate;
	if (Mirror.LastUserOperation != ReportedUserOperation)
	{
		ReportedUserOperation = Mirror.LastUserOperation;
		if (Mirror.LastUserStatus != Nexus::AIRuntime::ERuntimeStatus::Ready)
		{
			UE_LOG(LogNexusUtilityAgent, Warning, TEXT("%s Utility operation %llu failed asynchronously: status %u, detail %u"),
				*GetPathName(), static_cast<unsigned long long>(Mirror.LastUserOperation),
				static_cast<unsigned>(Mirror.LastUserStatus), static_cast<unsigned>(Mirror.LastUserDetail.Status));
		}
	}
#if !UE_BUILD_SHIPPING
	Nexus::AIRuntime::ObserveUtilityPackageSmoke(Mirror.Observation);
#endif
	return true;
}

Nexus::Utility::FUtilityAgentObservation UNexusUtilityAgentComponent::GetUtilityObservation() const
{
	return PullMirror() ? Mirror.Observation : Nexus::Utility::FUtilityAgentObservation{};
}

FNexusUtilityClientHandle UNexusUtilityAgentComponent::GetUtilityClientHandle() const
{
	return IsInGameThread() ? FNexusUtilityClientHandle{Session, Token} : FNexusUtilityClientHandle{};
}

Nexus::Utility::FUtilityClientResult UNexusUtilityAgentComponent::GetLastUtilitySubmission() const
{
	return IsInGameThread() ? LastSubmission
		: Nexus::Utility::FUtilityClientResult{Nexus::Utility::EUtilityClientStatus::InvalidInput};
}
