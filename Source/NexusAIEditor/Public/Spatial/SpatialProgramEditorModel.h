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
NEXUSAIEDITOR_API TArray<FProgramIssue> ValidateProgram(const UNexusSpatialQueryProgram& Asset);
}
