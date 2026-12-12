#pragma once

#include "Spatial/NexusSpatialQueryKind.h"
#include "Spatial/SpatialCookedQuery.h"
#include "Engine/DataAsset.h"
#include "NexusSpatialQuery.generated.h"

UCLASS()
class NEXUSAI_API UNexusSpatialQuery final : public UDataAsset
{
	GENERATED_BODY()

public:
	void Serialize(FArchive& Ar) override;
	void PreSave(FObjectPreSaveContext SaveContext) override;

	// Access on the game thread. The acquired immutable lease survives edits and asset lifetime.
	[[nodiscard]] Nexus::Spatial::FSpatialCookedQueryLease AcquireRevision() const { return Active; }
	[[nodiscard]] Nexus::Spatial::ESpatialStatus InstallCooked(TConstArrayView<uint8> Bytes);

#if WITH_EDITOR
	[[nodiscard]] Nexus::Spatial::ESpatialStatus CookAuthoring(Nexus::Spatial::FSpatialCookedQueryLease& Out) const;
	[[nodiscard]] Nexus::Spatial::ESpatialStatus RecookAuthoring();
#endif

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Query", meta = (ClampMin = "1"))
	int64 QueryId = 1;

	UPROPERTY(EditAnywhere, Category = "Query")
	ENexusSpatialQueryKind Kind = ENexusSpatialQueryKind::FindCover;

	UPROPERTY(EditAnywhere, Category = "Query", meta = (ClampMin = "0.001", ClampMax = "100", Units = "m"))
	double Radius = 25.0;

	UPROPERTY(EditAnywhere, Category = "Query", meta = (ClampMin = "0", ClampMax = "10000", Units = "m"))
	double MaxPathCost = 30.0;

	UPROPERTY(EditAnywhere, Category = "Query", meta = (ClampMin = "0", ClampMax = "1"))
	double MinCoverage = 0.6;

	UPROPERTY(EditAnywhere, Category = "Query")
	bool bAllowsNavFallback = false;

	UPROPERTY(EditAnywhere, Category = "Weights", meta = (ClampMin = "0", ClampMax = "1"))
	double CoverageWeight = 1.0;

	UPROPERTY(EditAnywhere, Category = "Weights", meta = (ClampMin = "0", ClampMax = "1"))
	double ProtectionWeight = 0.6;

	UPROPERTY(EditAnywhere, Category = "Weights", meta = (ClampMin = "0", ClampMax = "1"))
	double ProximityWeight = 0.5;

	UPROPERTY(EditAnywhere, Category = "Weights", meta = (ClampMin = "0", ClampMax = "1"))
	double PathWeight = 0.7;

	UPROPERTY(EditAnywhere, Category = "Weights", meta = (ClampMin = "0", ClampMax = "1"))
	double FiringPoseWeight = 0.8;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "128"))
	int32 CandidateLimit = 128;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "16"))
	int32 ResultLimit = 3;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "16"))
	int32 TopK = 8;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "1024"))
	int32 RayLimit = 128;

	UPROPERTY(EditAnywhere, Category = "Budgets", meta = (ClampMin = "1", ClampMax = "2048"))
	int32 SearchNodeLimit = 2048;
#endif

private:
	void ReadPayload(FArchive& Ar);
	void WritePayload(FArchive& Ar) const;

	static constexpr uint32 ArchiveVersion = 1;
	Nexus::Spatial::FSpatialCookedQueryLease Active;
};
