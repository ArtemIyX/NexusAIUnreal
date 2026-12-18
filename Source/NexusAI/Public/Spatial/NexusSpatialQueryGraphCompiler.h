#pragma once

#include "Spatial/NexusSpatialQueryProgram.h"

#if WITH_EDITOR
namespace Nexus::Spatial
{
enum class ESpatialGraphPinType : uint8
{
	Fallback, Candidates, Point, PointSet, Scalar, Metric, Predicate, PointOrSet
};

struct FSpatialGraphPinDefinition
{
	ENexusSpatialGraphPin Pin;
	ESpatialGraphPinType Type;
	bool bOutput = false;
	bool bMultiple = false;
};

struct FSpatialGraphIssue
{
	FGuid NodeId;
	int64 StageId = 0;
	FName Field;
	FText Message;
};

NEXUSAI_API TArray<FSpatialGraphPinDefinition> GetSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialGraphNode& Node);
NEXUSAI_API bool CanConnectSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialGraphLink& Link, FText& Reason);
NEXUSAI_API bool CanConnectSpatialGraphPins(const UNexusSpatialQueryProgram& Asset, const FNexusSpatialQueryGraph& Graph,
	const FNexusSpatialGraphLink& Link, FText& Reason);
NEXUSAI_API bool IsSpatialGraphMeasurement(const FNexusSpatialGraphNode& Node);
NEXUSAI_API bool IsSpatialGraphScalarStage(const FNexusSpatialGraphNode& Node);
NEXUSAI_API FGuid FindSpatialGraphBranch(const FNexusSpatialQueryGraph& Graph, FGuid NodeId);
NEXUSAI_API bool NormalizeSpatialGraphAuthoringMetadata(FNexusSpatialQueryGraph& Graph);
NEXUSAI_API bool BuildLegacySpatialGraph(const UNexusSpatialQueryProgram& Asset, FNexusSpatialQueryGraph& Out, FText& Error);
NEXUSAI_API void LayoutSpatialGraphVertically(FNexusSpatialQueryGraph& Graph);
NEXUSAI_API bool CompileSpatialGraphAuthoring(const UNexusSpatialQueryProgram& Asset,
	TArray<FNexusSpatialProgramBranch>& Out, TArray<FSpatialGraphIssue>& Issues);
}
#endif
