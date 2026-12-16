#include "NexusAIEditor.h"
#include "NexusAIAssetCategory.h"
#include "AssetToolsModule.h"
#include "Spatial/NexusSpatialPreviewScene.h"
#include "Spatial/SpatialPreviewVisualizer.h"
#include "Utility/UtilityEditorStyle.h"
#include "Editor/UnrealEdEngine.h"
#include "Misc/CoreDelegates.h"
#include "UnrealEdGlobals.h"

void FNexusAIEditorModule::StartupModule()
{
	Nexus::Utility::FUtilityEditorStyle::Register();
	// The creation menu snapshots the advanced categories before it queries the factories.
	const FAssetCategoryPath& Category = GetNexusAIAssetCategories()[0];
	FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().RegisterAdvancedAssetCategory(
		Category.GetCategory(), Category.GetCategoryText());
	if (GUnrealEd)
	{
		RegisterPreviewVisualizer();
	}
	else
	{
		PostEngineInit = FCoreDelegates::OnPostEngineInit.AddRaw(this, &FNexusAIEditorModule::RegisterPreviewVisualizer);
	}
}

void FNexusAIEditorModule::ShutdownModule()
{
	FCoreDelegates::OnPostEngineInit.Remove(PostEngineInit);
	if (GUnrealEd && bHasPreviewVisualizer)
	{
		GUnrealEd->UnregisterComponentVisualizer(UNexusSpatialPreviewScene::StaticClass()->GetFName());
	}
	Nexus::Utility::FUtilityEditorStyle::Unregister();
}

void FNexusAIEditorModule::RegisterPreviewVisualizer()
{
	if (GUnrealEd && !bHasPreviewVisualizer && !IsRunningCommandlet())
	{
		const TSharedRef<FSpatialPreviewVisualizer> Visualizer = MakeShared<FSpatialPreviewVisualizer>();
		GUnrealEd->RegisterComponentVisualizer(UNexusSpatialPreviewScene::StaticClass()->GetFName(), Visualizer);
		Visualizer->OnRegister();
		bHasPreviewVisualizer = true;
	}
}

IMPLEMENT_MODULE(FNexusAIEditorModule, NexusAIEditor)
