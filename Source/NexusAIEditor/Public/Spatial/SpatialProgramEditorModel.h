#pragma once

#include "Spatial/NexusSpatialQueryProgram.h"

namespace Nexus::Spatial::Editor
{
enum class EProgramPhase : uint8 { Generate, Transform, Measure, Filter, Score };

struct FProgramIssue
{
	int32 Branch = INDEX_NONE;
	int64 StageId = 0;
	FName Field;
	FText Message;
	FGuid GraphNodeId;
};

NEXUSAIEDITOR_API EProgramPhase PhaseOf(ENexusSpatialProgramStageKind Kind);
NEXUSAIEDITOR_API FText StageName(ENexusSpatialProgramStageKind Kind);
NEXUSAIEDITOR_API FText InputKindName(ENexusSpatialProgramInputKind Kind);
NEXUSAIEDITOR_API bool IsGroup(ENexusSpatialProgramStageKind Kind);
NEXUSAIEDITOR_API int32 FindGroupEnd(TConstArrayView<FNexusSpatialProgramStage> Stages, int32 Begin);
NEXUSAIEDITOR_API int64 AddStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, ENexusSpatialProgramStageKind Kind, int64 ParentGroup = 0);
NEXUSAIEDITOR_API bool RemoveStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, int64 StageId);
NEXUSAIEDITOR_API bool MoveStage(UNexusSpatialQueryProgram& Asset, int32 BranchIndex, int64 StageId, int32 Direction);
NEXUSAIEDITOR_API int64 AddInput(UNexusSpatialQueryProgram& Asset, ENexusSpatialProgramInputKind Kind);
NEXUSAIEDITOR_API void SyncTestBindings(const UNexusSpatialQueryProgram& Asset, FNexusSpatialProgramTestCase& Test);
// Names and links are editor authoring metadata. References retain stable input and node identities.
struct FMeasurementVariable
{
	FGuid BranchId;
	FGuid NodeId;
	FName OutputName;
	TArray<FGuid> Consumers;
};

NEXUSAIEDITOR_API int64 GetInputBinding(const UNexusSpatialQueryProgram& Asset, FGuid TargetId, ENexusSpatialGraphPin Pin);
NEXUSAIEDITOR_API FGuid GetMeasurementBinding(const UNexusSpatialQueryProgram& Asset, FGuid TargetId);
NEXUSAIEDITOR_API TArray<int64> GetCompatibleInputIds(const UNexusSpatialQueryProgram& Asset, FGuid TargetId, ENexusSpatialGraphPin Pin);
NEXUSAIEDITOR_API TArray<FGuid> GetCompatibleMeasurementIds(const UNexusSpatialQueryProgram& Asset, FGuid TargetId);
NEXUSAIEDITOR_API TArray<FMeasurementVariable> GetMeasurementVariables(const UNexusSpatialQueryProgram& Asset);
NEXUSAIEDITOR_API TArray<FGuid> GetInputConsumers(const UNexusSpatialQueryProgram& Asset, int64 InputId);
NEXUSAIEDITOR_API ENexusSpatialScalarBindingMode GetScalarBindingMode(const UNexusSpatialQueryProgram& Asset, FGuid TargetId);

// A failed replacement leaves the previous binding intact. Clearing permits an incomplete draft.
// Callers own the UE transaction and refresh the projected graph after a successful edit.
NEXUSAIEDITOR_API bool TrySetInputBinding(UNexusSpatialQueryProgram& Asset, FGuid TargetId, ENexusSpatialGraphPin Pin, int64 InputId, FText& Reason);
NEXUSAIEDITOR_API bool TrySetMeasurementBinding(UNexusSpatialQueryProgram& Asset, FGuid TargetId, FGuid ProducerId, FText& Reason);
NEXUSAIEDITOR_API FName MakeUniqueMeasurementOutputName(const FNexusSpatialQueryGraph& Graph, FGuid ProducerId, FName SuggestedName);
NEXUSAIEDITOR_API bool TryRenameMeasurementOutput(UNexusSpatialQueryProgram& Asset, FGuid ProducerId, FName OutputName, FText& Reason);
NEXUSAIEDITOR_API bool TrySetScalarBindingMode(UNexusSpatialQueryProgram& Asset, FGuid TargetId, ENexusSpatialScalarBindingMode Mode, FText& Reason);
NEXUSAIEDITOR_API bool TryRemoveNamedInput(UNexusSpatialQueryProgram& Asset, int64 InputId, FText& Reason);
NEXUSAIEDITOR_API TArray<FProgramIssue> ValidateProgram(const UNexusSpatialQueryProgram& Asset);
}
