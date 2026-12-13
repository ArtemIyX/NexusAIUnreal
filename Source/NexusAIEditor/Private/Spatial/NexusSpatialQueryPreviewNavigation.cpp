#include "Spatial/NexusSpatialQueryPreview.h"
#include "SpatialEditorPreviewState.h"
#include "Editor.h"
#include "EditorViewportClient.h"

namespace Nexus::Spatial::Editor
{
void FSpatialEditorPreviewState::RequestViewportFrames() const
{
	if (!GEditor || !World.IsValid()) { return; }
	for (FEditorViewportClient* Viewport : GEditor->GetAllViewportClients())
	{
		if (Viewport && Viewport->GetWorld() == World.Get())
		{
			Viewport->RequestRealTimeFrames(2);
		}
	}
}
}
