#pragma once

#include "UtilityEditorNavigationItem.h"
#include "Utility/UtilityEditorPresentation.h"
#include "Utility/UtilityEditorSession.h"
#include "Utility/UtilityWeightFitter.h"
#include "EditorUndoClient.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SComboBox.h"

class IDetailsView;
class IPropertyRowGenerator;
class IPropertyHandle;
class FActiveTimerHandle;
class SBox;
class SScrollBox;
class ITableRow;
class SSearchBox;
class STableViewBase;
template<typename ItemType> class SListView;
class SMultiLineEditableTextBox;
class STextBlock;
class SVerticalBox;
class UNexusUtilityPreviewInput;
struct FAssetData;
struct FPropertyChangedEvent;

namespace Nexus::Utility
{
class SUtilityPreviewFacts;
class SUtilityChoicePicker;
class SUtilityEditorFade;
class FUtilityAssetToolkit final : public FAssetEditorToolkit, public FEditorUndoClient
{
public:
	~FUtilityAssetToolkit() override;
	[[nodiscard]] bool Initialize(UNexusUtilityProfile& InProfile, UNexusUtilityFixtureSet* InSet);
	FName GetToolkitFName() const override;
	FText GetBaseToolkitName() const override;
	FText GetToolkitName() const override;
	FText GetToolkitToolTipText() const override;
	FString GetWorldCentricTabPrefix() const override;
	FLinearColor GetWorldCentricTabColorScale() const override;
	void RegisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	void UnregisterTabSpawners(const TSharedRef<FTabManager>& Manager) override;
	bool MatchesContext(const FTransactionContext& Context,
		const TArray<TPair<UObject*, FTransactionObjectEvent>>& Objects) const override;
	void PostUndo(bool bSuccess) override;
	void PostRedo(bool bSuccess) override;

protected:
	void OnAssetsSaved(const TArray<UObject*>& SavedObjects) override;

private:
	using FNavigationItem = TSharedPtr<FUtilityEditorNavigationItem>;
	enum class EStatusTone : uint8 { Neutral, Success, Warning, Error };
	struct FNavigationCategory
	{
		TArray<FNavigationItem> VisibleItems;
		TSharedPtr<SListView<FNavigationItem>> List;
		TWeakPtr<SUtilityEditorFade> Fade;
		float UnfilteredScrollOffset = 0.0F;
		int32 Total = 0;
		FText CountText;
		bool bExpanded = true;
	};
	[[nodiscard]] TSharedRef<SDockTab> SpawnAuthoring(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SWidget> MakeAuthoringHeader();
	[[nodiscard]] TSharedRef<SDockTab> SpawnFixtures(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SWidget> MakeDecisionPreview();
	[[nodiscard]] TSharedRef<SWidget> MakeFixtureSelector();
	[[nodiscard]] TSharedRef<SWidget> MakeFixtureTools();
	[[nodiscard]] TSharedRef<SWidget> MakeLiveControls();
	[[nodiscard]] TSharedRef<SWidget> MakeProfileStructure();
	[[nodiscard]] TSharedRef<ITableRow> MakeProfileRow(FNavigationItem Item, const TSharedRef<STableViewBase>& Owner);
	[[nodiscard]] TSharedRef<SWidget> MakePreviewResults();
	void RefreshPreviewResults();
	void RefreshPreviewInputs();
	[[nodiscard]] FReply CreateFallback();
	[[nodiscard]] FReply AddProfileEntry(EUtilityEditorItemKind Kind);
	[[nodiscard]] FReply CreateReferenceItem(EUtilityEditorItemKind Kind, TSharedRef<IPropertyHandle> Handle);
	int32 AppendProfileEntry(EUtilityEditorItemKind Kind, const TSharedPtr<IPropertyHandle>& Reference = nullptr);
	[[nodiscard]] FReply RemoveSelectedProfileEntry();
	void RequestAuthoringForm(FName FocusField = NAME_None);
	EActiveTimerReturnType RebuildAuthoringForm(double CurrentTime, float DeltaTime);
	[[nodiscard]] FText GetStatus() const;
	[[nodiscard]] FSlateColor GetStatusColor() const;
	[[nodiscard]] EStatusTone GetHeaderTone() const;
	[[nodiscard]] bool ShowsValidationIssue() const;
	[[nodiscard]] FText GetHeaderTitle() const;
	[[nodiscard]] FText GetHeaderDetail() const;
	[[nodiscard]] FText GetHeaderAction() const;
	void SetStatus(FText Message, EStatusTone Tone = EStatusTone::Neutral);
	[[nodiscard]] FReply RevealStatusTarget();
	[[nodiscard]] FString GetFixtureSetPath() const;
	[[nodiscard]] const FNexusUtilityDecisionFixture* GetFixture() const;
	[[nodiscard]] UNexusUtilityAgentComponent* FindSelectedAgent() const;
	[[nodiscard]] bool HasFixture() const;
	[[nodiscard]] bool HasFitSet() const;
	[[nodiscard]] bool CanApply() const;
	[[nodiscard]] bool HasFrozen() const;
	void RebuildNavigation(EUtilityEditorItemKind ChangedKind = EUtilityEditorItemKind::None);
	void FilterNavigation(const FText& Search);
	void RefreshNavigationFilter(EUtilityEditorItemKind ChangedKind = EUtilityEditorItemKind::None);
	void RevealNavigationItem(FNavigationItem Item, FName FocusField = NAME_None);
	void SynchronizeNavigationSelection();
	void PlayNavigationFeedback(EUtilityEditorItemKind Kind);
	void SetNavigationMotionEnabled(bool bEnabled);
	[[nodiscard]] bool IsNavigationHiddenByFilter() const;
	[[nodiscard]] FReply HandleNavigationKey(const FGeometry& Geometry, const FKeyEvent& Event, EUtilityEditorItemKind Kind);
	[[nodiscard]] FReply DeleteNavigationItem(FNavigationItem Item);
	[[nodiscard]] FReply JumpToValidationField();
	[[nodiscard]] FReply RevealPreviewOption(FUtilityOptionId Id);
	void RebuildFixtures();
	void RefreshCurve();
	void Navigate(FNavigationItem Item, ESelectInfo::Type SelectInfo);
	void ActivateAuthoringTab();
	void SelectFixture(int32 Index);
	void SelectFixtureSet(const FAssetData& Asset);
	void HandleAuthoringChanged(const FPropertyChangedEvent& Event);
	void HandleFixtureChanged(const FPropertyChangedEvent& Event);
	void HandleDraftChanged(const FPropertyChangedEvent& Event);
	void HandleManualInputChanged();
	void InvalidatePreview(bool bRefreshCurve = true);
	void InvalidateAuthoring(EUtilityEditorItemKind ChangedKind = EUtilityEditorItemKind::None);
	void QueueAuthoringCook();
	void CancelAuthoringCook();
	EActiveTimerReturnType CookAuthoringAfterEdit(double CurrentTime, float DeltaTime);
	FUtilityProfileError CompileAuthoringCurve(const UNexusUtilityProfile& Asset);
	void ShowPreview(FUtilityEditorPreview Preview, const FNexusUtilityDecisionFixture* Inputs = nullptr);
	void SetValidationDiagnostic(FUtilityProfileError Error);
	void ShowResults(const FString& Text, TOptional<FUtilityEditorPreviewView> Output = {});
	[[nodiscard]] FReply ValidateCook();
	[[nodiscard]] FReply ImportProfileJson();
	[[nodiscard]] FReply ExportProfileJson();
	[[nodiscard]] FReply RunPreview();
	[[nodiscard]] FReply PreviewDraft();
	[[nodiscard]] FReply PreviewFixture();
	[[nodiscard]] FReply LoadFixtureInput();
	[[nodiscard]] FReply RunFixtures();
	[[nodiscard]] FReply FitWeights();
	[[nodiscard]] FReply ApplyFit();
	[[nodiscard]] FReply RecordLive();
	[[nodiscard]] FReply FreezeLive();
	[[nodiscard]] FReply TweakFrozen();
	[[nodiscard]] FReply ReplayFrozen();

	static const FName AuthoringTab;
	static const FName FixtureTab;
	TWeakObjectPtr<UNexusUtilityProfile> Profile;
	TWeakObjectPtr<UNexusUtilityFixtureSet> FixtureSet;
	TWeakObjectPtr<UNexusUtilityAgentComponent> Recording;
	TStrongObjectPtr<UNexusUtilityPreviewInput> Draft;
	TSharedPtr<SScrollBox> AuthoringScroll;
	TSharedPtr<SBox> AuthoringBody;
	TWeakPtr<FActiveTimerHandle> AuthoringCookTimer;
	double AuthoringCookDue = 0.0;
	EUtilityEditorItemKind DisplayedAuthoringKind = EUtilityEditorItemKind::None;
	int32 DisplayedAuthoringIndex = INDEX_NONE;
	int32 DisplayedAuthoringId = 0;
	bool bAuthoringCookPending = false;
	bool bCookedCurveStale = false;
	bool bAdvancedOptionExpanded = false;
	bool bIdentityExpanded = false;
	TSharedPtr<IPropertyRowGenerator> AuthoringGenerator;
	FName AuthoringFocus;
	bool bAuthoringRefreshQueued = false;
	TSharedPtr<IDetailsView> FixtureDetails;
	TSharedPtr<IDetailsView> DraftDetails;
	TSharedPtr<SVerticalBox> Curves;
	TSharedPtr<SMultiLineEditableTextBox> Results;
	TSharedPtr<SMultiLineEditableTextBox> DecisionDetails;
	TSharedPtr<SSearchBox> NavigationSearch;
	FNavigationCategory NavigationCategories[3];
	TSharedPtr<SUtilityPreviewFacts> PreviewFacts;
	TSharedPtr<SVerticalBox> PreviewRows;
	TSharedPtr<SUtilityChoicePicker> FixtureCombo;
	TArray<FNavigationItem> NavigationItems;
	FString NavigationFilter;
	FNavigationItem Navigation;
	int32 FixtureIndex = INDEX_NONE;
	int32 SelectedFixtureId = 0;
	FUtilityEditorSession Session;
	FUtilityRuntimeProfileLease Cooked;
	FUtilityFitResult Proposal;
	FText Status;
	EStatusTone StatusTone = EStatusTone::Neutral;
	FNavigationItem StatusTarget;
	FName StatusTargetField;
	bool bStatusTargetsFixtureSet = false;
	bool bCreatingReference = false;
	bool bUseUtilityMotion = true;
	FString ResultText;
	FUtilityEditorDiagnostic ValidationDiagnostic;
	FText ValidationTitle;
	FText ValidationAction;
	FText FallbackCreationNotice;
	FText PreviewIssue;
	TOptional<FUtilityEditorPreviewView> PreviewOutput;
	TOptional<FNexusUtilityDecisionFixture> CurveInputs;
	FUtilityTargetKey CurveTarget;
	FUtilityOptionId CurveTargetOption = 0;
	bool bPreviewStale = false;
	bool bCurveUsesFrozenCapture = false;
	bool bUseFixtureInput = false;
	bool bRegisteredForUndo = false;
};
}
