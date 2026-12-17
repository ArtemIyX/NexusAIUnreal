#include "NexusSpatialQueryAssetDefinitions.h"
#include "NexusAIAssetCategory.h"
#include "SpatialQueryAssetToolkit.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryProgram.h"

namespace
{
template<typename AssetType>
EAssetCommandResult OpenSpatialAssets(const FAssetOpenArgs& Args)
{
	using Nexus::Spatial::Editor::FSpatialQueryAssetToolkit;
	if (Args.OpenMethod != EAssetOpenMethod::Edit || !FSpatialQueryAssetToolkit::CanOpen())
	{
		return EAssetCommandResult::Unhandled;
	}

	bool bOpened = false;
	for (AssetType* Asset : Args.LoadObjects<AssetType>())
	{
		bOpened |= IsValid(Asset) && FSpatialQueryAssetToolkit::Open(*Asset);
	}
	return bOpened ? EAssetCommandResult::Handled : EAssetCommandResult::Unhandled;
}
}

FText UNexusSpatialQueryAssetDefinition::GetAssetDisplayName() const
{
	return NSLOCTEXT("NexusSpatial", "SpatialType", "Spatial Query");
}

TSoftClassPtr<UObject> UNexusSpatialQueryAssetDefinition::GetAssetClass() const
{
	return UNexusSpatialQuery::StaticClass();
}

FLinearColor UNexusSpatialQueryAssetDefinition::GetAssetColor() const
{
	return FLinearColor::FromSRGBColor(FColor(119, 199, 245));
}

TConstArrayView<FAssetCategoryPath> UNexusSpatialQueryAssetDefinition::GetAssetCategories() const
{
	return GetNexusAIAssetCategories();
}

FAssetOpenSupport UNexusSpatialQueryAssetDefinition::GetAssetOpenSupport(const FAssetOpenSupportArgs& Args) const
{
	return {Args.OpenMethod, Args.OpenMethod == EAssetOpenMethod::Edit && Nexus::Spatial::Editor::FSpatialQueryAssetToolkit::CanOpen()};
}

EAssetCommandResult UNexusSpatialQueryAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	return OpenSpatialAssets<UNexusSpatialQuery>(OpenArgs);
}

FText UNexusSpatialQueryProgramAssetDefinition::GetAssetDisplayName() const
{
	return NSLOCTEXT("NexusSpatial", "ProgramType", "Custom Spatial Query");
}

TSoftClassPtr<UObject> UNexusSpatialQueryProgramAssetDefinition::GetAssetClass() const
{
	return UNexusSpatialQueryProgram::StaticClass();
}

FLinearColor UNexusSpatialQueryProgramAssetDefinition::GetAssetColor() const
{
	return FLinearColor::FromSRGBColor(FColor(185, 166, 255));
}

TConstArrayView<FAssetCategoryPath> UNexusSpatialQueryProgramAssetDefinition::GetAssetCategories() const
{
	return GetNexusAIAssetCategories();
}

FAssetOpenSupport UNexusSpatialQueryProgramAssetDefinition::GetAssetOpenSupport(const FAssetOpenSupportArgs& Args) const
{
	return {Args.OpenMethod, Args.OpenMethod == EAssetOpenMethod::Edit && Nexus::Spatial::Editor::FSpatialQueryAssetToolkit::CanOpen()};
}

EAssetCommandResult UNexusSpatialQueryProgramAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	return OpenSpatialAssets<UNexusSpatialQueryProgram>(OpenArgs);
}
