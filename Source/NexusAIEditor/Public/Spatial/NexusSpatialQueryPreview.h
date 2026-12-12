#pragma once

#include "Spatial/SpatialEditorPreviewSession.h"
#include "Spatial/SpatialEditorPreviewTileLease.h"
#include "Spatial/SpatialPreviewMode.h"
#include "Spatial/SpatialPreviewObservationSample.h"
#include "Spatial/SpatialPreviewTileAddress.h"
#include "GameFramework/Actor.h"
#include <array>
#include "NexusSpatialQueryPreview.generated.h"

class UNexusSpatialQuery;

UCLASS()
class NEXUSAIEDITOR_API ANexusSpatialQueryPreview final : public AActor
{
	GENERATED_BODY()

public:
	ANexusSpatialQueryPreview();
	void Tick(float DeltaSeconds) override;
	void Destroyed() override;
	void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	void PostUnregisterAllComponents() override;
	[[nodiscard]] bool ShouldTickIfViewportsOnly() const override;
	[[nodiscard]] bool IsEditorOnly() const override;

	UFUNCTION(CallInEditor, Category = "Spatial preview")
	void RunPreview();

	UFUNCTION(CallInEditor, Category = "Spatial preview")
	void CancelPreview();

	[[nodiscard]] const Nexus::Spatial::Editor::FSpatialEditorPreviewSession& GetPreview() const { return Preview; }
	[[nodiscard]] bool IsRunningPreview() const { return bIsWaitingForTile || Preview.IsPending(); }

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview")
	ESpatialPreviewMode Mode = ESpatialPreviewMode::QueryAsset;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview", meta = (EditCondition = "Mode == ESpatialPreviewMode::QueryAsset"))
	TObjectPtr<UNexusSpatialQuery> Query;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview", meta = (Units = "cm", EditCondition = "Mode == ESpatialPreviewMode::QueryAsset"))
	FVector TargetOffset = FVector(400.0, 0.0, 65.0);

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview|Overwatch", meta = (EditCondition = "Mode == ESpatialPreviewMode::Overwatch"))
	TArray<FSpatialPreviewObservationSample> ObservationSamples;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview|Overwatch", meta = (Units = "m", EditCondition = "Mode == ESpatialPreviewMode::Overwatch"))
	double OverwatchRadius = 25.0;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview|Overwatch", meta = (Units = "m", EditCondition = "Mode == ESpatialPreviewMode::Overwatch"))
	double OverwatchEyeHeight = 1.65;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview|Overwatch", meta = (ClampMin = "0", ClampMax = "1", EditCondition = "Mode == ESpatialPreviewMode::Overwatch"))
	double MinVisibleFraction = 0.5;

	UPROPERTY(EditInstanceOnly, Category = "Spatial preview")
	bool bShowRays = true;

	UPROPERTY(VisibleInstanceOnly, Transient, Category = "Spatial preview")
	FString PreviewStatus;

private:
	void AdvancePreview();
	void AdvancePreviewInternal();
	void FinishPreview(Nexus::Spatial::ESpatialStatus Status, bool bPublished = false);
	void ReleasePreview();
	[[nodiscard]] Nexus::Spatial::ESpatialStatus FindPreviewTile(const FVector& Origin,
		Nexus::Spatial::Editor::FSpatialPreviewTileAddress& Out) const;
	[[nodiscard]] bool IsPreviewTileCurrent() const;
	[[nodiscard]] Nexus::Spatial::ESpatialStatus PrepareContext(const FTransform& Transform);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus PrepareOverwatchContext(const FTransform& Transform);
	[[nodiscard]] Nexus::Spatial::ESpatialStatus AcquireTile(UNexusSpatialWorldSubsystem& Host);

	TWeakObjectPtr<UNexusSpatialWorldSubsystem> PreviewHost;
	Nexus::Spatial::FSpatialEditorPreviewTileLease TileLease;
	Nexus::Spatial::Editor::FSpatialPreviewTileAddress TileAddress;
	int32 WaitingForTileTicks = 0;
	uint64 PreviewEpoch = 0;
	bool bIsAdvancing = false;
	bool bIsWaitingForTile = false;
	std::array<Nexus::Spatial::FSpatialObservationSample, Nexus::Spatial::FSpatialOverwatchDefinition::MaxSamples> CapturedSamples;
	Nexus::Spatial::FSpatialCookedQueryLease WaitingDefinition;
	Nexus::Spatial::FSpatialWorldQueryRequest Context;
	Nexus::Spatial::Editor::FSpatialEditorPreviewSession Preview;
};
