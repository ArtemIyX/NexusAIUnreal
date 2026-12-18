#pragma once

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "NexusSpatialEdGraph.generated.h"

UCLASS(Transient)
class UNexusSpatialEdGraph : public UEdGraph
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<UNexusSpatialQueryProgram> Asset;
	FSimpleDelegate OnAuthoringChanged;
	bool bRebuildingProjection = false;
	bool bBatchEditing = false;
	bool bShowAllReferenceWires = false;
	uint64 CaptionRevision = 0;
	TMap<FGuid, UEdGraphNode*> ProjectedNodes;

	void RebuildProjection();
	UEdGraphNode* FindNode(FGuid Id) const;
	const FNexusSpatialGraphNode* FindRecord(FGuid Id) const;
	UEdGraphNode* AddDefinition(FNexusSpatialGraphNode Definition, const FVector2f& Location);
	void DeleteNodes(const TSet<FGuid>& Ids);
	void SyncLayout();
	void CopyLayoutFromAsset();
	void Changed();
	int64 NextStageId() const;
};

UCLASS(Transient)
class UNexusSpatialEdGraphNode : public UEdGraphNode
{
	GENERATED_BODY()

public:
	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FText GetTooltipText() const override;
	virtual bool CanUserDeleteNode() const override;
	virtual bool CanDuplicateNode() const override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual bool Modify(bool bAlwaysMarkDirty = true) override;
};

UCLASS(Transient)
class UNexusSpatialEdGraphComment : public UEdGraphNode_Comment
{
	GENERATED_BODY()

public:
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual bool Modify(bool bAlwaysMarkDirty = true) override;
	virtual void OnRenameNode(const FString& NewName) override;
	virtual void ResizeNode(const FVector2f& NewSize) override;
};

UCLASS()
class UNexusSpatialEdGraphSchema : public UEdGraphSchema
{
	GENERATED_BODY()

public:
	virtual const FPinConnectionResponse CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const override;
	virtual bool TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const override;
	virtual void BreakPinLinks(UEdGraphPin& TargetPin, bool bSendsNodeNotification) const override;
	virtual void BreakSinglePinLink(UEdGraphPin* SourcePin, UEdGraphPin* TargetPin) const override;
	virtual void BreakNodeLinks(UEdGraphNode& TargetNode) const override;
	virtual bool ShouldAlwaysPurgeOnModification() const override;
	virtual FConnectionDrawingPolicy* CreateConnectionDrawingPolicy(int32 BackLayer, int32 FrontLayer, float ZoomFactor,
		const FSlateRect& ClippingRect, FSlateWindowElementList& DrawElements, UEdGraph* Graph) const override;
	virtual void SetNodePosition(UEdGraphNode* Node, const FVector2f& Position) const override;
	virtual FLinearColor GetPinTypeColor(const FEdGraphPinType& PinType) const override;
	virtual void GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const override;
};
