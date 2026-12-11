#pragma once

#include "Engine/DataAsset.h"
#include "Utility/Authoring/NexusUtilityBucket.h"
#include "Utility/Authoring/NexusUtilityFact.h"
#include "Utility/Authoring/NexusUtilityOption.h"
#include "Utility/Authoring/NexusUtilitySelectionMode.h"
#include "Utility/UtilityRuntimeProfile.h"
#include "NexusUtilityProfile.generated.h"

UCLASS()
class NEXUSAI_API UNexusUtilityProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	virtual void Serialize(FArchive& Ar) override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;

	// Publication and access are serialized on the game thread. Hold the returned revision while it is in use.
	[[nodiscard]] Nexus::Utility::FUtilityRuntimeProfileLease AcquireRevision() const { return Active; }
	// A view borrowed from the current revision. Retain the lease to extend the lifetime.
	[[nodiscard]] TConstArrayView<uint8> GetCookedBytes() const;
	[[nodiscard]] Nexus::Utility::FUtilityProfileError InstallCooked(TConstArrayView<uint8> Bytes);

#if WITH_EDITOR
	[[nodiscard]] Nexus::Utility::FUtilityProfileError CookAuthoring(
		Nexus::Utility::FUtilityRuntimeProfileLease& OutProfile) const;
	[[nodiscard]] Nexus::Utility::FUtilityProfileError RecookAuthoring();
#endif

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 ProfileId = 1;

	UPROPERTY(EditAnywhere, Category = "Utility")
	int32 FallbackOptionId = 0;

	UPROPERTY(EditAnywhere, Category = "Utility")
	float SwitchMargin = 0.0F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	ENexusUtilitySelectionMode Selection = ENexusUtilitySelectionMode::Best;

	UPROPERTY(EditAnywhere, Category = "Utility", meta = (EditCondition = "Selection == ENexusUtilitySelectionMode::WeightedTopN"))
	int32 TopCount = 2;

	UPROPERTY(EditAnywhere, Category = "Utility", meta = (EditCondition = "Selection == ENexusUtilitySelectionMode::WeightedTopN"))
	float TopWindow = 0.1F;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<FNexusUtilityFact> Facts;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<FNexusUtilityBucket> Buckets;

	UPROPERTY(EditAnywhere, Category = "Utility")
	TArray<FNexusUtilityOption> Options;
#endif

private:
	void ReadCookedRevision(FArchive& Ar);
	void WriteCookedRevision(FArchive& Ar) const;

	static constexpr uint32 PayloadVersion = 1;

	Nexus::Utility::FUtilityRuntimeProfileLease Active;
};
