#pragma once

#include "UtilityEditorNavigationItem.h"
#include "Utility/UtilityEditorSession.h"
#include "Utility/UtilityWeightFitter.h"
#include "EditorUndoClient.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SComboBox.h"

class IDetailsView;
class SMultiLineEditableTextBox;
class STextBlock;
class SVerticalBox;
class UNexusUtilityPreviewInput;
struct FAssetData;
struct FPropertyChangedEvent;

namespace Nexus::Utility
{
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
	void PostUndo(bool bSuccess) override;
	void PostRedo(bool bSuccess) override;

protected:
	void OnAssetsSaved(const TArray<UObject*>& SavedObjects) override;

private:
	using FNavigationItem = TSharedPtr<FUtilityEditorNavigationItem>;
	using FFixtureItem = TSharedPtr<int32>;
	[[nodiscard]] TSharedRef<SDockTab> SpawnAuthoring(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SDockTab> SpawnFixtures(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SDockTab> SpawnReview(const FSpawnTabArgs& Args);
	[[nodiscard]] TSharedRef<SWidget> MakeFixtureSelector();
	[[nodiscard]] TSharedRef<SWidget> MakeReviewControls();
	[[nodiscard]] TSharedRef<SWidget> MakeLiveControls();
	[[nodiscard]] static TSharedRef<SWidget> MakeNavigationEntry(FNavigationItem Item);
	[[nodiscard]] TSharedRef<SWidget> MakeFixtureEntry(FFixtureItem Item) const;
	[[nodiscard]] FText GetNavigationText() const;
	[[nodiscard]] FText GetFixtureText() const;
	[[nodiscard]] FText GetStatus() const;
	[[nodiscard]] FString GetFixtureSetPath() const;
	[[nodiscard]] const FNexusUtilityDecisionFixture* GetFixture() const;
	[[nodiscard]] UNexusUtilityAgentComponent* FindSelectedAgent() const;
	[[nodiscard]] bool HasFixture() const;
	[[nodiscard]] bool HasFitSet() const;
	[[nodiscard]] bool CanApply() const;
	[[nodiscard]] bool HasFrozen() const;
	void RebuildNavigation();
	void RebuildFixtures();
	void RefreshCurve();
	void Navigate(FNavigationItem Item, ESelectInfo::Type SelectInfo);
	void SelectFixture(FFixtureItem Item, ESelectInfo::Type SelectInfo);
	void SelectFixtureSet(const FAssetData& Asset);
	void HandleAuthoringChanged(const FPropertyChangedEvent& Event);
	void InvalidateAuthoring();
	void ShowPreview(FUtilityEditorPreview Preview);
	void ShowResults(const FString& Text);
	[[nodiscard]] FReply ValidateCook();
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
	static const FName ReviewTab;
	TWeakObjectPtr<UNexusUtilityProfile> Profile;
	TWeakObjectPtr<UNexusUtilityFixtureSet> FixtureSet;
	TWeakObjectPtr<UNexusUtilityAgentComponent> Recording;
	TStrongObjectPtr<UNexusUtilityPreviewInput> Draft;
	TSharedPtr<IDetailsView> AuthoringDetails;
	TSharedPtr<IDetailsView> FixtureDetails;
	TSharedPtr<IDetailsView> DraftDetails;
	TSharedPtr<SVerticalBox> Curves;
	TSharedPtr<SMultiLineEditableTextBox> Results;
	TSharedPtr<SComboBox<FNavigationItem>> NavigationCombo;
	TSharedPtr<SComboBox<FFixtureItem>> FixtureCombo;
	TArray<FNavigationItem> NavigationItems;
	TArray<FFixtureItem> FixtureItems;
	FNavigationItem Navigation;
	int32 FixtureIndex = INDEX_NONE;
	FUtilityEditorSession Session;
	FUtilityRuntimeProfileLease Cooked;
	FUtilityFitResult Proposal;
	FText Status;
	FString ResultText;
	bool bRegisteredForUndo = false;
};
}
