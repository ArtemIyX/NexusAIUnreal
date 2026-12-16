#pragma once

#include "AssetDefinitionDefault.h"
#include "NexusUtilityProfileAssetDefinition.generated.h"

UCLASS()
class UNexusUtilityProfileAssetDefinition : public UAssetDefinitionDefault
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
