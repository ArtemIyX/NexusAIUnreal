#pragma once

#include "Spatial/SpatialProgramEditorModel.h"
#include "Spatial/NexusSpatialQueryGraphCompiler.h"
#include "SpatialEditorWidgets.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SBox;
class SScrollBox;
class SVerticalBox;
class UEdGraph;
struct FInputChord;

namespace Nexus::Spatial::Editor
{
class SSpatialNativeGraph;

class SSpatialProgramEditor final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSpatialProgramEditor) {}
		SLATE_ARGUMENT(UNexusSpatialQueryProgram*, Asset)
		SLATE_EVENT(FSimpleDelegate, OnSave)
	SLATE_END_ARGS()

	void Construct(const FArguments& Arguments);
	void Refresh();
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
#if WITH_DEV_AUTOMATION_TESTS
	TSharedPtr<SButton> MakePaletteButtonForAutomation(ENexusSpatialProgramStageKind Kind);
	void FlushRefreshForAutomation();
	UEdGraph* GetEdGraphForAutomation() const;
	FNexusSpatialQueryGraph CopySelectedGraphForAutomation() const;
	void PasteGraphForAutomation(const FNexusSpatialQueryGraph& Clipboard, bool bSameAsset);
	bool SelectNodesForAutomation(TConstArrayView<FGuid> NodeIds);
	bool ProcessShortcutForAutomation(const FKeyEvent& Event);
	bool SpawnShortcutForAutomation(const FInputChord& Chord, const FVector2f& Location);
#endif

private:
	using EKind = ENexusSpatialProgramStageKind;
	using EInput = ENexusSpatialProgramInputKind;
	enum class ESelection : uint8 { Stage, Input, GraphNode, Test, Settings };
	struct FTestReport { bool bPassed = false; FString Detail; };
	struct FPaletteEntry
	{
		EProgramPhase Phase;
		FText Caption;
		TOptional<EKind> Kind;
		bool bHeading = false;
		TOptional<FNexusSpatialProgramStage> Defaults;
		FText ToolTip;
	};
	using FPaletteItem = TSharedPtr<FPaletteEntry>;

	TSharedRef<SWidget> MakeToolbar();
	TSharedRef<SWidget> MakeAssetHeader();
	TSharedRef<SWidget> MakeStructure();
	TSharedRef<SWidget> MakeGraphWorkspace();
	TSharedRef<SWidget> MakeDetails();
	TSharedRef<SWidget> MakeTests();
	void RebuildStructure();
	void RebuildPalette();
	TSharedRef<ITableRow> MakePaletteRow(FPaletteItem Item, const TSharedRef<STableViewBase>& Owner);
	TSharedRef<SButton> MakePaletteButton(const FPaletteEntry& Entry);
	void RebuildGraph();
	void RebuildInspector();
	void RebuildTests();
	void RebuildValidation();

	TSharedRef<SWidget> MakeRow(FText Name, FText Detail, TAttribute<bool> Selected, FOnClicked Action);
	TSharedRef<SWidget> MakeAddMenu(FText Caption, FOnGetContent Content, float WrapWidth = 0.0F);
	TSharedRef<SWidget> MakeInputBinding(ENexusSpatialGraphPin Pin, FName Key, FText Caption, FText Help);
	TSharedRef<SWidget> MakeMeasurementBinding();
	TSharedRef<SWidget> MakeScalarBinding(const FNexusSpatialProgramStage& Entry);
	TSharedRef<SWidget> MakeConsumers(const TArray<FGuid>& Consumers);
	FText NodeLabel(FGuid Id) const;
	FText BranchLabel(FGuid Id) const;
	FText InputLabel(int64 Id) const;
	void OnNativeNodeSelected(FGuid Id);
	void OnNativeGraphChanged();

	TSharedRef<SWidget> MakeStageInspector(const FNexusSpatialProgramStage& Selected);
	TSharedRef<SWidget> MakeInputInspector(const FNexusSpatialProgramInput& Selected);
	TSharedRef<SWidget> MakeTestInspector(const FNexusSpatialProgramTestCase& Selected);
	TSharedRef<SWidget> MakeSettingsInspector();
	TSharedRef<SWidget> MakeGraphNodeInspector(const FNexusSpatialGraphNode& Node);
	TSharedRef<SWidget> InspectorTitle(FText Title, FText Detail);
	TSharedRef<SWidget> InspectorField(FName Key, FText Caption, const TSharedRef<SWidget>& Control, FText Help = {});
	template<typename ValueType>
	TSharedRef<SWidget> StageNumber(FName Key, FText Caption, ValueType FNexusSpatialProgramStage::*Member, FText Help = {});
	TSharedRef<SWidget> StagePicker(FName Key, FText Caption, TArray<FChoice> Entries,
		TFunction<int64(const FNexusSpatialProgramStage&)> Get, TFunction<void(FNexusSpatialProgramStage&, int64)> Set, FText Help = {});
	TSharedRef<SWidget> VectorEditor(FVector Value, TFunction<void(FVector)> Set);
	TSharedRef<SWidget> MakeScoreCurve(const FNexusSpatialProgramStage& Stage);
	TSharedRef<SWidget> MakeTestBinding(int32 TestIndex, const FNexusSpatialProgramTestInput& Binding);

	void Select(ESelection Kind, int64 Id);
	FReply SelectGraphNode(FGuid Id);
	FReply AddBranch();
	FReply AddContextInput(EInput Kind);
	FReply DeleteSelected();
	FReply DeleteInputDefinition();
	FReply AddTest();
	FReply RunTests(bool bSelectedOnly = false);
	FReply Validate();
	FReply Save();
	FReply ImportJson();
	FReply ExportJson();
	FReply RevealIssue(const FSpatialGraphIssue& Issue);
	void Edit(FText TransactionLabel, FName Property, TFunction<bool(UNexusSpatialQueryProgram&)> Change, bool bProject = false);
	void EditStage(FName Property, int64 StageId, TFunction<void(FNexusSpatialProgramStage&)> Change);
	void EditTest(int32 Index, TFunction<void(FNexusSpatialProgramTestCase&)> Change);
	void RequestRefresh(bool bAll = true);
	EActiveTimerReturnType RefreshDeferred(double CurrentTime, float DeltaTime);
	void NormalizeSelection();
	void UpdateValidation(bool bExplicit);
	FText StatusText() const;
	FSlateColor StatusColor() const;
	const FNexusSpatialGraphNode* GraphNode(FGuid Id) const;
	const FNexusSpatialGraphNode* StageNode(int64 Id) const;
	TArray<FGuid> OrderedBranches() const;
	TArray<FNexusSpatialGraphLink> OrderedPredicates(FGuid GroupId) const;
	FReply ReorderPredicate(FGuid GroupId, FGuid ChildId, int32 Direction);
	const FNexusSpatialProgramStage* Stage(int64 Id) const;
	const FNexusSpatialProgramInput* Input(int64 Id) const;

	TWeakObjectPtr<UNexusSpatialQueryProgram> Asset;
	FSimpleDelegate OnSave;
	ESelection Selection = ESelection::Settings;
	int64 SelectedId = 0;
	FGuid SelectedGraphId;
	FString PaletteFilter;
	FString BindingFilter;
	int32 PreviewTestIndex = INDEX_NONE;
	FName FocusField;
	FText ActionNotice;
	bool bValidated = false;
	bool bValidationPending = false;
	bool bRefreshQueued = false;
	bool bRebuildAll = false;
	bool bProjectGraph = false;
	bool bRefreshingGraph = false;
	TArray<FSpatialGraphIssue> Issues;
	TMap<int32, FTestReport> TestReports;
	TMap<FName, TWeakPtr<SWidget>> InspectorFields;
	TSharedPtr<SVerticalBox> BranchList;
	TSharedPtr<SVerticalBox> InputList;
	TSharedPtr<SVerticalBox> VariableList;
	TArray<FPaletteItem> PaletteItems;
	TArray<FPaletteItem> VisiblePaletteItems;
	TSharedPtr<SListView<FPaletteItem>> PaletteList;
	TSharedPtr<SSpatialNativeGraph> NativeGraph;
	TSharedPtr<SBox> InspectorContent;
	TSharedPtr<SBox> InspectorFooter;
	TSharedPtr<SVerticalBox> TestsContent;
	TSharedPtr<SVerticalBox> ValidationContent;
	TSharedPtr<SScrollBox> InspectorScroll;
};
}
