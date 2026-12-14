#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "Utility/NexusUtilityProfile.h"
#include "AssetRegistry/AssetData.h"
#include "IDetailsView.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace Nexus::Utility
{
TSharedRef<SDockTab> FUtilityAssetToolkit::SpawnAuthoring(const FSpawnTabArgs&)
{
	FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	AuthoringDetails = Properties.CreateDetailView(FDetailsViewArgs{});
	AuthoringDetails->SetObject(Profile.Get());
	AuthoringDetails->OnFinishedChangingProperties().AddSP(this, &FUtilityAssetToolkit::HandleAuthoringChanged);
	const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::PanelTab)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F)
		[
			SAssignNew(NavigationCombo, SComboBox<FNavigationItem>)
			.OptionsSource(&NavigationItems)
			.OnGenerateWidget_Static(&FUtilityAssetToolkit::MakeNavigationEntry)
			.OnSelectionChanged(this, &FUtilityAssetToolkit::Navigate)
			[SNew(STextBlock).Text(this, &FUtilityAssetToolkit::GetNavigationText)]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F, 0.0F, 6.0F, 6.0F)
		[
			SNew(SBox).MaxDesiredHeight(190.0F)
			[SNew(SScrollBox) + SScrollBox::Slot()[SAssignNew(Curves, SVerticalBox)]]
		]
		+ SVerticalBox::Slot().FillHeight(1.0F)[AuthoringDetails.ToSharedRef()]
	];
	RefreshCurve();
	return Tab;
}

TSharedRef<SDockTab> FUtilityAssetToolkit::SpawnFixtures(const FSpawnTabArgs&)
{
	FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FixtureDetails = Properties.CreateDetailView(FDetailsViewArgs{});
	FixtureDetails->SetObject(FixtureSet.Get());
	FixtureDetails->OnFinishedChangingProperties().AddSP(this, &FUtilityAssetToolkit::HandleAuthoringChanged);
	return SNew(SDockTab).TabRole(ETabRole::PanelTab)[FixtureDetails.ToSharedRef()];
}

TSharedRef<SDockTab> FUtilityAssetToolkit::SpawnReview(const FSpawnTabArgs&)
{
	FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	DraftDetails = Properties.CreateDetailView(FDetailsViewArgs{});
	DraftDetails->SetObject(Draft.Get());
	return SNew(SDockTab).TabRole(ETabRole::PanelTab)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F)[MakeFixtureSelector()]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F, 0.0F, 6.0F, 4.0F)[MakeReviewControls()]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F, 0.0F, 6.0F, 4.0F)[MakeLiveControls()]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.0F, 2.0F)
		[
			SNew(STextBlock).Text(this, &FUtilityAssetToolkit::GetStatus).AutoWrapText(true)
		]
		+ SVerticalBox::Slot().FillHeight(0.47F).Padding(6.0F, 2.0F)[DraftDetails.ToSharedRef()]
		+ SVerticalBox::Slot().FillHeight(0.53F).Padding(6.0F)
		[
			SAssignNew(Results, SMultiLineEditableTextBox)
			.IsReadOnly(true)
			.Text(FText::FromString(ResultText))
		]
	];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeFixtureSelector()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().FillWidth(1.0F).Padding(0.0F, 0.0F, 6.0F, 0.0F)
		[
			SNew(SObjectPropertyEntryBox)
			.AllowedClass(UNexusUtilityFixtureSet::StaticClass())
			.ObjectPath(this, &FUtilityAssetToolkit::GetFixtureSetPath)
			.OnObjectChanged(this, &FUtilityAssetToolkit::SelectFixtureSet)
		]
		+ SHorizontalBox::Slot().FillWidth(1.0F)
		[
			SAssignNew(FixtureCombo, SComboBox<FFixtureItem>)
			.OptionsSource(&FixtureItems)
			.OnGenerateWidget(this, &FUtilityAssetToolkit::MakeFixtureEntry)
			.OnSelectionChanged(this, &FUtilityAssetToolkit::SelectFixture)
			[SNew(STextBlock).Text(this, &FUtilityAssetToolkit::GetFixtureText)]
		];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeReviewControls()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 4.0F)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "ValidateCook", "Validate Cook")).OnClicked(this, &FUtilityAssetToolkit::ValidateCook)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "PreviewInput", "Preview Input")).OnClicked(this, &FUtilityAssetToolkit::PreviewDraft)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "PreviewFixture", "Preview Fixture")).OnClicked(this, &FUtilityAssetToolkit::PreviewFixture)
				.IsEnabled(this, &FUtilityAssetToolkit::HasFixture)]
			+ SHorizontalBox::Slot().AutoWidth()
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "CopyFixture", "Copy to Input")).OnClicked(this, &FUtilityAssetToolkit::LoadFixtureInput)
				.IsEnabled(this, &FUtilityAssetToolkit::HasFixture)]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "RunFixtures", "Run Fixture Set")).OnClicked(this, &FUtilityAssetToolkit::RunFixtures)
				.IsEnabled(this, &FUtilityAssetToolkit::HasFitSet)]
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "FitWeights", "Fit Weights")).OnClicked(this, &FUtilityAssetToolkit::FitWeights)
				.IsEnabled(this, &FUtilityAssetToolkit::HasFitSet)]
			+ SHorizontalBox::Slot().AutoWidth()
			[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "ApplyFit", "Apply Proposal")).OnClicked(this, &FUtilityAssetToolkit::ApplyFit)
				.IsEnabled(this, &FUtilityAssetToolkit::CanApply)]
		];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeLiveControls()
{
	return SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
		[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "RecordLive", "Record Selected Agent"))
			.ToolTipText(NSLOCTEXT("NexusUtility", "RecordHelp", "Select one Game or PIE actor using this profile. Record its next scheduled decision."))
			.OnClicked(this, &FUtilityAssetToolkit::RecordLive)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
		[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "FreezeLive", "Freeze Capture")).OnClicked(this, &FUtilityAssetToolkit::FreezeLive)]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0F, 0.0F, 4.0F, 0.0F)
		[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "TweakFrozen", "Tweak Input")).OnClicked(this, &FUtilityAssetToolkit::TweakFrozen)
			.IsEnabled(this, &FUtilityAssetToolkit::HasFrozen)]
		+ SHorizontalBox::Slot().AutoWidth()
		[SNew(SButton).Text(NSLOCTEXT("NexusUtility", "ReplayFrozen", "Replay Capture")).OnClicked(this, &FUtilityAssetToolkit::ReplayFrozen)
			.IsEnabled(this, &FUtilityAssetToolkit::HasFrozen)];
}
}
