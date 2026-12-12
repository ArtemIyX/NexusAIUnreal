#include "SpatialPreviewVisualizer.h"
#include "Spatial/NexusSpatialQueryPreview.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Engine/Engine.h"
#include "SceneManagement.h"
#include "SceneView.h"

using namespace Nexus::Spatial;
using namespace Nexus::Spatial::Editor;

FLinearColor FSpatialPreviewVisualizer::ColorFor(const FSpatialPreviewDrawRecord& Record)
{
	switch (Record.Kind)
	{
	case ESpatialPreviewDrawKind::Origin:
		return FLinearColor(0.25F, 0.65F, 1.0F);
	case ESpatialPreviewDrawKind::Target:
		return FLinearColor(1.0F, 0.70F, 0.18F);
	case ESpatialPreviewDrawKind::ClearRay:
		return FLinearColor(0.15F, 0.58F, 0.75F);
	case ESpatialPreviewDrawKind::BlockedRay:
		return FLinearColor(0.95F, 0.30F, 0.25F);
	case ESpatialPreviewDrawKind::Pose:
		return FLinearColor::Green;
	case ESpatialPreviewDrawKind::Candidate:
		if (Record.Disposition == ESpatialQueryDisposition::Selected)
		{
			return FLinearColor::Green;
		}
		if (Record.Disposition == ESpatialQueryDisposition::Ranked)
		{
			return FLinearColor(0.35F, 0.7F, 0.42F);
		}
		if (Record.Disposition == ESpatialQueryDisposition::BoundPruned)
		{
			return FLinearColor(0.65F, 0.57F, 0.46F);
		}
		return FLinearColor(0.88F, 0.30F, 0.35F);
	}
	return FLinearColor::White;
}

void FSpatialPreviewVisualizer::DrawVisualizationHUD(const UActorComponent* Component, const FViewport*,
	const FSceneView* View, FCanvas* Canvas)
{
	const ANexusSpatialQueryPreview* Preview = Component ? Cast<ANexusSpatialQueryPreview>(Component->GetOwner()) : nullptr;
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	if (!IsValid(Preview) || !View || !Canvas || !Font)
	{
		return;
	}
	const FVector2D LabelOffset(7.0, -13.0);
	for (const FSpatialPreviewLabel& Label : Preview->GetPreview().GetLabels())
	{
		FVector2D Pixel;
		if (View->WorldToPixel(Label.Record.Start, Pixel))
		{
			FCanvasTextItem Item(Pixel + LabelOffset, FText::FromString(Label.Text), Font, ColorFor(Label.Record));
			Item.EnableShadow(FLinearColor::Black);
			Canvas->DrawItem(Item);
		}
	}
}

void FSpatialPreviewVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView*, FPrimitiveDrawInterface* PDI)
{
	const ANexusSpatialQueryPreview* Preview = Component ? Cast<ANexusSpatialQueryPreview>(Component->GetOwner()) : nullptr;
	if (!IsValid(Preview) || !PDI)
	{
		return;
	}
	constexpr float MarkerSize = 9.0F;
	constexpr float SelectedSize = 14.0F;
	constexpr float PoseWidth = 2.0F;
	constexpr float RayWidth = 1.0F;
	for (const FSpatialPreviewDrawRecord& Record : Preview->GetPreview().GetDrawRecords())
	{
		const FLinearColor Color = ColorFor(Record);
		const bool bIsRay = Record.Kind == ESpatialPreviewDrawKind::ClearRay || Record.Kind == ESpatialPreviewDrawKind::BlockedRay;
		if (bIsRay)
		{
			if (Preview->bShowRays)
			{
				PDI->DrawLine(Record.Start, Record.End, Color, SDPG_World, RayWidth);
			}
			continue;
		}
		if (Record.Kind == ESpatialPreviewDrawKind::Pose)
		{
			PDI->DrawLine(Record.Start, Record.End, Color, SDPG_Foreground, PoseWidth);
			PDI->DrawPoint(Record.End, Color, SelectedSize, SDPG_Foreground);
			continue;
		}
		PDI->DrawPoint(Record.Start, Color, Record.Disposition == ESpatialQueryDisposition::Selected ? SelectedSize : MarkerSize,
			SDPG_Foreground);
	}
}
