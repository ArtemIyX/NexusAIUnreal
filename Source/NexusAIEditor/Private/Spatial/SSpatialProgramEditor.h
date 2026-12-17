#pragma once

#include "Spatial/SpatialProgramEditorModel.h"
#include "SpatialEditorWidgets.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SScrollBox;
class SVerticalBox;
class SScaleBox;
class SConstraintCanvas;

namespace Nexus::Spatial::Editor
{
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

private:
	using EKind = ENexusSpatialProgramStageKind;
	using EInput = ENexusSpatialProgramInputKind;
	enum class ESelection : uint8 { Stage, Input, Test, Settings };
	struct FTestReport { bool bPassed = false; FString Detail; };

	TSharedRef<SWidget> MakeToolbar();
	TSharedRef<SWidget> MakeAssetHeader();
	TSharedRef<SWidget> MakeStructure();
	TSharedRef<SWidget> MakeGraphWorkspace();
	TSharedRef<SWidget> MakeDetails();
	TSharedRef<SWidget> MakeTests();
	void RebuildStructure();
	void RebuildPalette();
	void RebuildGraph();
	void RebuildInspector();
	void RebuildTests();
	void RebuildValidation();

	TSharedRef<SWidget> MakeRow(FText Name, FText Detail, TAttribute<bool> Selected, FOnClicked Action);
	TSharedRef<SWidget> MakeStageMenu(EProgramPhase Phase, int64 ParentGroup = 0);
	TSharedRef<SWidget> MakeAddMenu(FText Caption, FOnGetContent Content);
	TSharedRef<SWidget> MakeStageCard(int32 Index, int32 End, float Width, bool bNested);
	float StageHeight(int32 Index, int32 End) const;
	FText StageDescription(const FNexusSpatialProgramStage& Stage) const;
	FText InputLabel(int64 Id) const;
	FText MetricLabel(int32 Slot) const;
	FSlateColor StageOutline(int64 Id) const;
	bool IsStageSelected(int64 Id) const;
	FReply FitGraph();
	FReply ZoomGraph(float Delta);
	FText ZoomText() const;

	TSharedRef<SWidget> MakeStageInspector(const FNexusSpatialProgramStage& Selected);
	TSharedRef<SWidget> MakeInputInspector(const FNexusSpatialProgramInput& Selected);
	TSharedRef<SWidget> MakeTestInspector(const FNexusSpatialProgramTestCase& Selected);
	TSharedRef<SWidget> MakeSettingsInspector();
	TSharedRef<SWidget> InspectorTitle(FText Title, FText Detail);
	TSharedRef<SWidget> InspectorField(FName Key, FText Caption, const TSharedRef<SWidget>& Control, FText Help = {});
	template<typename ValueType>
	TSharedRef<SWidget> StageNumber(FName Key, FText Caption, ValueType FNexusSpatialProgramStage::*Member, FText Help = {});
	TSharedRef<SWidget> StagePicker(FName Key, FText Caption, TArray<FChoice> Entries,
		TFunction<int64(const FNexusSpatialProgramStage&)> Get, TFunction<void(FNexusSpatialProgramStage&, int64)> Set, FText Help = {});
	TSharedRef<SWidget> VectorEditor(FVector Value, TFunction<void(FVector)> Set);
	TArray<FChoice> ContextChoices(EKind Kind, bool bParameter) const;
	TArray<FChoice> MetricChoices() const;
	TSharedRef<SWidget> MakeScoreCurve(const FNexusSpatialProgramStage& Stage);
	TSharedRef<SWidget> MakeTestBinding(int32 TestIndex, const FNexusSpatialProgramTestInput& Binding);

	void Select(ESelection Kind, int64 Id);
	FReply SelectBranch(int32 Index);
	FReply AddBranch();
	FReply AddContextInput(EInput Kind);
	FReply AddProgramStage(EKind Kind, int64 ParentGroup = 0);
	FReply DeleteSelected();
	FReply MoveSelected(int32 Direction);
	FReply MoveBranch(int32 Direction);
	FReply AddTest();
	FReply RunTests(bool bSelectedOnly = false);
	FReply Validate();
	FReply Save();
	FReply RevealIssue(const FProgramIssue& Issue);
	void Edit(FText TransactionLabel, FName Property, TFunction<bool(UNexusSpatialQueryProgram&)> Change);
	void EditStage(FName Property, int64 StageId, TFunction<void(FNexusSpatialProgramStage&)> Change);
	void EditTest(int32 Index, TFunction<void(FNexusSpatialProgramTestCase&)> Change);
	void RequestRefresh(bool bAll = true);
	EActiveTimerReturnType RefreshDeferred(double CurrentTime, float DeltaTime);
	void NormalizeSelection();
	void UpdateValidation(bool bExplicit);
	FText StatusText() const;
	FSlateColor StatusColor() const;
	const FNexusSpatialProgramBranch* Branch() const;
	const FNexusSpatialProgramStage* Stage(int64 Id) const;
	const FNexusSpatialProgramInput* Input(int64 Id) const;

	TWeakObjectPtr<UNexusSpatialQueryProgram> Asset;
	FSimpleDelegate OnSave;
	int32 BranchIndex = 0;
	ESelection Selection = ESelection::Settings;
	int64 SelectedId = 0;
	float Zoom = 1.0F;
	float GraphHeight = 390.0F;
	FString PaletteFilter;
	FName FocusField;
	FText ActionNotice;
	bool bValidated = false;
	bool bRefreshQueued = false;
	bool bRebuildAll = false;
	bool bRevealGraphSelection = false;
	TArray<FProgramIssue> Issues;
	TMap<int32, FTestReport> TestReports;
	TMap<FName, TWeakPtr<SWidget>> InspectorFields;
	TMap<int64, TWeakPtr<SWidget>> GraphNodes;
	TSharedPtr<SVerticalBox> BranchList;
	TSharedPtr<SVerticalBox> InputList;
	TSharedPtr<SVerticalBox> PaletteList;
	TSharedPtr<SBox> GraphContent;
	TSharedPtr<SBox> GraphViewport;
	TSharedPtr<SScrollBox> GraphHorizontal;
	TSharedPtr<SScrollBox> GraphVertical;
	TSharedPtr<SBox> InspectorContent;
	TSharedPtr<SBox> InspectorFooter;
	TSharedPtr<SVerticalBox> TestsContent;
	TSharedPtr<SVerticalBox> ValidationContent;
	TSharedPtr<SScrollBox> InspectorScroll;
};
}
