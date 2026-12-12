#pragma once

#include "Components/ActorComponent.h"
#include "AIRuntime/UtilityClientSession.h"
#include "NexusUtilityAgentComponent.generated.h"

class UNexusUtilityProfile;

struct FNexusUtilityClientHandle
{
	Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> Session;
	Nexus::Utility::FUtilityClientToken Token;
};

UCLASS(ClassGroup=(NexusAI), meta=(BlueprintSpawnableComponent))
class NEXUSAI_API UNexusUtilityAgentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UNexusUtilityAgentComponent();
	~UNexusUtilityAgentComponent() override;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TObjectPtr<UNexusUtilityProfile> Profile;

	// Leave empty to bind the initial profile's leaves. Add leaves to allow later options after a recook.
	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<int32> HfsmBindings;

	UPROPERTY(EditAnywhere, Category = "Utility")
	bool bUseFarCadence = false;

	// Game-thread external client calls. Success means queued; read the mirror for asynchronous server rejection.
	[[nodiscard]] Nexus::Utility::FUtilityProfileError SetOwnBodyFacts(
		std::span<const Nexus::Utility::FUtilityFactSample> Samples, bool bWake = false);
	[[nodiscard]] Nexus::Utility::FUtilityProfileError PublishTargets(
		std::uint64_t Sequence, std::span<const Nexus::Utility::FUtilityTargetSample> Targets);
	void WakeUtility();
	void CompleteUtilityOption();
	[[nodiscard]] Nexus::Utility::FUtilityAgentObservation GetUtilityObservation() const;
	[[nodiscard]] FNexusUtilityClientHandle GetUtilityClientHandle() const;
	[[nodiscard]] Nexus::Utility::FUtilityClientResult GetLastUtilitySubmission() const;
#if WITH_EDITOR
	// Queue an arm without waking Utility; copy stays unreadable until its matching natural decision arrives.
	[[nodiscard]] bool RequestUtilityCapture();
	[[nodiscard]] bool CopyUtilityCapture(Nexus::Utility::FUtilityDecisionCapture& Out) const;
#endif

protected:
	void BeginPlay() override;
	void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void RefreshExternalInputs();
	void RecordSubmission(Nexus::Utility::FUtilityClientResult Result);
	[[nodiscard]] Nexus::Utility::FUtilityProfileError SubmissionError(Nexus::Utility::FUtilityClientResult Result);
	[[nodiscard]] bool PullMirror() const;

	Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityClientSession> Session;
	Nexus::Utility::FUtilityClientToken Token;
	mutable Nexus::Utility::FUtilityClientMirror Mirror;
	Nexus::Utility::FUtilityClientResult LastSubmission;
	Nexus::AIRuntime::FUtilityRevisionKey SubmittedProfile;
	bool bSubmittedFar = false;
	bool bHasSubmittedProfile = false;
	std::uint64_t DesiredCaptureGeneration = 0;
	mutable std::uint64_t ReportedUserOperation = 0;
	Nexus::Utility::EUtilityClientStatus ReportedRejection = Nexus::Utility::EUtilityClientStatus::Ready;
};
