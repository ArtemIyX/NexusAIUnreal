#pragma once

#include "Engine/DataAsset.h"
#include "Utility/NexusUtilityDecisionFixture.h"
#include "NexusUtilityFixtureSet.generated.h"

class UNexusUtilityProfile;

UCLASS()
class NEXUSAIEDITOR_API UNexusUtilityFixtureSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Fixtures", AssetRegistrySearchable)
	int32 SetId = 0;

	UPROPERTY(EditAnywhere, Category = "Fixtures")
	TSoftObjectPtr<UNexusUtilityProfile> Profile;

	UPROPERTY(EditAnywhere, Category = "Fixtures")
	TArray<FNexusUtilityDecisionFixture> Fixtures;
};
