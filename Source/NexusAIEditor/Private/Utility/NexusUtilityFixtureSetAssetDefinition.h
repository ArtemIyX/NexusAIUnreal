#pragma once

#include "AssetDefinitionDefault.h"
#include "NexusUtilityFixtureSetAssetDefinition.generated.h"

UCLASS()
class UNexusUtilityFixtureSetAssetDefinition : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	FText GetAssetDisplayName() const override;
	TSoftClassPtr<UObject> GetAssetClass() const override;
	FLinearColor GetAssetColor() const override;
	TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	FAssetOpenSupport GetAssetOpenSupport(const FAssetOpenSupportArgs& Args) const override;
	EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
};
