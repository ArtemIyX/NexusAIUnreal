#pragma once

#include "ComponentVisualizer.h"
#include "Spatial/SpatialPreviewDrawRecord.h"

class FSpatialPreviewVisualizer final : public FComponentVisualizer
{
public:
	void DrawVisualization(const UActorComponent* Component, const FSceneView* View, FPrimitiveDrawInterface* PDI) override;
	void DrawVisualizationHUD(const UActorComponent* Component, const FViewport* Viewport, const FSceneView* View, FCanvas* Canvas) override;

private:
	[[nodiscard]] static FLinearColor ColorFor(const Nexus::Spatial::Editor::FSpatialPreviewDrawRecord& Record);
};
