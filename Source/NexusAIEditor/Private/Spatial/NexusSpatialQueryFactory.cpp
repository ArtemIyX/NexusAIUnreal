#include "NexusSpatialQueryFactory.h"
#include "NexusAIAssetCategory.h"
#include "AssetToolsModule.h"
#include "Spatial/NexusSpatialQuery.h"

UNexusSpatialQueryFactory::UNexusSpatialQueryFactory()
{
	SupportedClass = UNexusSpatialQuery::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

FText UNexusSpatialQueryFactory::GetDisplayName() const
{
	return NSLOCTEXT("NexusSpatial", "SpatialQueryAssetType", "Spatial Query");
}

uint32 UNexusSpatialQueryFactory::GetMenuCategories() const
{
	const FName Category = GetNexusAIAssetCategories()[0].GetCategory();
	return FAssetToolsModule::GetModule().Get().FindAdvancedAssetCategory(Category);
}

UObject* UNexusSpatialQueryFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext*)
{
	if (!Class || !Class->IsChildOf(SupportedClass))
	{
		return nullptr;
	}
	return NewObject<UNexusSpatialQuery>(Parent, Class, Name, Flags | RF_Transactional);
}
