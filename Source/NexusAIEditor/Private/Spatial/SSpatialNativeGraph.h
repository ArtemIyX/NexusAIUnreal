#pragma once

#include "GraphEditor.h"
#include "Spatial/NexusSpatialEdGraph.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class FUICommandList;

namespace Nexus::Spatial::Editor
{
DECLARE_DELEGATE_OneParam(FOnSpatialGraphNodeSelected, FGuid);

class SSpatialNativeGraph : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSpatialNativeGraph) {}
		SLATE_ARGUMENT(UNexusSpatialQueryProgram*, Asset)
		SLATE_EVENT(FSimpleDelegate, OnGraphChanged)
		SLATE_EVENT(FOnSpatialGraphNodeSelected, OnNodeSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void RefreshFromAsset();
	void SelectNode(FGuid Id);
	void SetIssues(const TArray<FSpatialGraphIssue>& Issues);
	UEdGraph* GetEdGraph() const;
	FReply AddStage(const FNexusSpatialProgramStage& Defaults);
	FReply AddBranch();
	FReply AddContext(int64 InputId);
	FReply AddResult();
	FReply AddComment();
	FReply DeleteSelected();
	FReply AutoLayout();
	bool AreAllReferenceWiresVisible() const;
	void SetAllReferenceWiresVisible(bool bVisible);
#if WITH_DEV_AUTOMATION_TESTS
	bool SelectNodesForAutomation(TConstArrayView<FGuid> NodeIds);
	bool ProcessShortcutForAutomation(const FKeyEvent& Event);
	bool SpawnShortcutForAutomation(const FInputChord& Chord, const FVector2f& Location);
#endif

private:
	void SelectionChanged(const FGraphPanelSelectionSet& Selected);
	void ExecuteDelete();
	void Copy();
	bool CopyToClipboard();
	void Cut();
	void Paste();
	void Duplicate();
	bool CanDelete() const;
	bool CanCopy() const;
	TSet<FGuid> SelectedIds() const;
	FNexusSpatialQueryGraph CopySelected() const;
	void PasteGraph(const FNexusSpatialQueryGraph& Clipboard);
	FVector2f NewNodePosition() const;
	void AddDefinition(FNexusSpatialGraphNode Definition);
	FReply AddCommentAt(const FVector2f& Location);
	FReply SpawnNodeByShortcut(FInputChord Chord, const FVector2f& Location);

	TStrongObjectPtr<UNexusSpatialEdGraph> Graph;
	TSharedPtr<FUICommandList> CommandList;
	TSharedPtr<SGraphEditor> GraphEditor;
	FOnSpatialGraphNodeSelected NodeSelected;
};
}
