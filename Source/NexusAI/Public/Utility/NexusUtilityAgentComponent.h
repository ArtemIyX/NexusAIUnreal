#pragma once

#include "Components/ActorComponent.h"
#include "Utility/UtilityAgentObservation.h"
#include "Utility/UtilityTargetSample.h"
#include "Utility/Profile/UtilityProfileError.h"
#include "NexusRuntimeSupport/FallibleOwner.h"
#include "NexusUtilityAgentComponent.generated.h"

class UNexusUtilityProfile;
class UNexusUtilityWorldSubsystem;

namespace Nexus::Utility
{
class FUtilityAgentState;
class FUtilityRuntimeEvaluator;
struct FUtilityHostFrame;
#if WITH_EDITOR
struct FUtilityDecisionCapture;
#endif
}

UCLASS(ClassGroup=(NexusAI), meta=(BlueprintSpawnableComponent))
class NEXUSAI_API UNexusUtilityAgentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UNexusUtilityAgentComponent();
	~UNexusUtilityAgentComponent() override;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TObjectPtr<UNexusUtilityProfile> Profile;

	// Leave empty to bind the initial profile's leaves. Specify additional leaves to allow later options after a recook.
	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<int32> HfsmBindings;

	UPROPERTY(EditAnywhere, Category = "Utility")
	bool bUseFarCadence = false;

	// Runtime methods are game-thread only. Off-thread mutations are rejected and observation returns an empty value.
	// Copy samples taken by the owning body provider. Personality samples may accompany own-body values.
	[[nodiscard]] Nexus::Utility::FUtilityProfileError SetOwnBodyFacts(
		std::span<const Nexus::Utility::FUtilityFactSample> Samples, bool bWake = false);

	// A completed empty frame revokes all targets. Admit at most 16 sanitized subjects per frame.
	// Generation history covers 256 distinct subjects per registration, including revoked and pruned observations.
	// EndPlay followed by a new registration is required to reset that history.
	[[nodiscard]] Nexus::Utility::FUtilityProfileError PublishTargets(
		std::uint64_t Sequence, std::span<const Nexus::Utility::FUtilityTargetSample> Targets);

	void WakeUtility();
	void CompleteUtilityOption();
	[[nodiscard]] Nexus::Utility::FUtilityAgentObservation GetUtilityObservation() const;
#if WITH_EDITOR
	// Capture the next admitted decision. Copy returns an owned snapshot once it has been recorded.
	[[nodiscard]] bool RequestUtilityCapture();
	[[nodiscard]] bool CopyUtilityCapture(Nexus::Utility::FUtilityDecisionCapture& Out) const;
#endif

protected:
	void BeginPlay() override;
	void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class UNexusUtilityWorldSubsystem;

	[[nodiscard]] bool HasWake(Nexus::Utility::FUtilityTick Tick) const;
	[[nodiscard]] bool RunUtility(Nexus::Utility::FUtilityRuntimeEvaluator& Evaluator,
		Nexus::Utility::FUtilityHostFrame& Frame, std::uint64_t AgentId, Nexus::Utility::FUtilityTick Due, bool bWoke,
		bool bMeasure);

	Nexus::RuntimeSupport::TShared<Nexus::Utility::FUtilityAgentState> State;
};
