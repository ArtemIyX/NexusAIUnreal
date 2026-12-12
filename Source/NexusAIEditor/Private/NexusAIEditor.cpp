#include "NexusAIEditor.h"
#include "Spatial/NexusSpatialPreviewScene.h"
#include "Spatial/SpatialPreviewVisualizer.h"
#include "Editor/UnrealEdEngine.h"
#include "Misc/CoreDelegates.h"
#include "UnrealEdGlobals.h"

void FNexusAIEditorModule::StartupModule()
{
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
