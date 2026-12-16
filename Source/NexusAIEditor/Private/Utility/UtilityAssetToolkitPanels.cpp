#include "UtilityAssetToolkit.h"
#include "NexusUtilityPreviewInput.h"
#include "SUtilityChoicePicker.h"
#include "SUtilityPreviewFacts.h"
#include "UtilityEditorStyle.h"
#include "Utility/NexusUtilityProfile.h"
#include "AssetRegistry/AssetData.h"
#include "IDetailsView.h"
#include "PropertyCustomizationHelpers.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityEditor"

namespace Nexus::Utility
{
namespace
{
TSharedRef<SWidget> MakeWorkspacePanel(const FText& Title, const FText& Context, const TSharedRef<SWidget>& Content)
{
	return SNew(SBorder)
		.BorderImage(FUtilityEditorStyle::Brush(TEXT("Outline"))).Padding(1.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Panel"))).Padding(FMargin(13.0F, 10.0F))
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.0F)
					[
						SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(STextBlock).Text(Context)
						.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
					]
				]
			]
			+ SVerticalBox::Slot().FillHeight(1.0F)
			[
				SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Chrome"))).Padding(0.0F)
				[
					Content
				]
			]
		];
}
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeAuthoringHeader()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Chrome"))).Padding(FMargin(20.0F, 14.0F))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 12.0F, 0.0F)
				[
					SNew(SBox).WidthOverride(38.0F).HeightOverride(38.0F)
					[
						SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Selection")))
						.HAlign(HAlign_Center).VAlign(VAlign_Center)
						[
							SNew(STextBlock).Text(LOCTEXT("ProfileIcon", "▥"))
							.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Accent")))
							.Font(FUtilityEditorStyle::Font(TEXT("ItemTitle")))
						]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center).Padding(0.0F, 0.0F, 16.0F, 0.0F)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text_Lambda([this]
						{
							const UNexusUtilityProfile* Asset = Profile.Get();
							return Asset ? FText::FromString(Asset->GetName()) : GetBaseToolkitName();
						})
						.Font(FUtilityEditorStyle::Font(TEXT("AssetTitle"))).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 3.0F, 0.0F, 0.0F)
					[
						SNew(STextBlock).Text(LOCTEXT("AssetType", "Utility Profile"))
						.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 6.0F, 0.0F)
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
					.Text(LOCTEXT("ImportJson", "Import JSON…")).OnClicked(this, &FUtilityAssetToolkit::ImportProfileJson)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 12.0F, 0.0F)
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
					.Text(LOCTEXT("ExportJson", "Export JSON…")).OnClicked(this, &FUtilityAssetToolkit::ExportProfileJson)
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::PrimaryButton())
					.Text(LOCTEXT("ValidateProfile", "Validate profile")).OnClicked(this, &FUtilityAssetToolkit::ValidateCook)
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 1.0F, 0.0F, 12.0F)
		[
			SNew(SBox).HeightOverride(62.0F)
			[
				SNew(SBorder).Padding(FMargin(20.0F, 8.0F))
				.BorderImage_Lambda([this]
				{
					const EStatusTone Tone = GetHeaderTone();
					return FUtilityEditorStyle::Brush(Tone == EStatusTone::Error ? TEXT("ValidationPanel")
						: Tone == EStatusTone::Success ? TEXT("SuccessPanel") : TEXT("Chrome"));
				})
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.0F, 0.0F, 12.0F, 0.0F)
					[
						SNew(SBox).WidthOverride(18.0F)
						[
							SNew(STextBlock).Text_Lambda([this]
							{
								const EStatusTone Tone = GetHeaderTone();
								return Tone == EStatusTone::Success ? LOCTEXT("ValidMark", "✓")
									: Tone == EStatusTone::Neutral ? LOCTEXT("ReadyMark", "·") : LOCTEXT("IssueMark", "!");
							})
							.Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
							.ColorAndOpacity(this, &FUtilityAssetToolkit::GetStatusColor)
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight()
						[
							SNew(STextBlock).Text(this, &FUtilityAssetToolkit::GetHeaderTitle)
							.Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
							.ColorAndOpacity(this, &FUtilityAssetToolkit::GetStatusColor).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
						]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 3.0F, 0.0F, 0.0F)
						[
							SNew(STextBlock).Text(this, &FUtilityAssetToolkit::GetHeaderDetail)
							.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted"))).OverflowPolicy(ETextOverflowPolicy::Ellipsis)
							.ToolTipText(this, &FUtilityAssetToolkit::GetHeaderDetail)
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12.0F, 0.0F, 0.0F, 0.0F)
					[
						SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
						.Text(this, &FUtilityAssetToolkit::GetHeaderAction)
						.ForegroundColor(this, &FUtilityAssetToolkit::GetStatusColor)
						.Visibility_Lambda([this] { return GetHeaderAction().IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
						.OnClicked(this, &FUtilityAssetToolkit::RevealStatusTarget)
					]
				]
			]
		];
}

TSharedRef<SDockTab> FUtilityAssetToolkit::SpawnAuthoring(const FSpawnTabArgs&)
{
	const bool bResumeCook = bAuthoringCookPending;
	CancelAuthoringCook();
	const TSharedRef<SWidget> Form = SAssignNew(AuthoringScroll, SScrollBox)
		+ SScrollBox::Slot().Padding(19.0F, 16.0F, 19.0F, 13.0F)
		[
			SAssignNew(AuthoringBody, SBox)
		];
	const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::PanelTab)
	[
		SNew(SBorder).BorderImage(FUtilityEditorStyle::Brush(TEXT("Canvas"))).Padding(0.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				MakeAuthoringHeader()
			]
			+ SVerticalBox::Slot().FillHeight(1.0F).Padding(20.0F, 0.0F)
			[
				SNew(SSplitter).Orientation(Orient_Horizontal).PhysicalSplitterHandleSize(2.0F)
				+ SSplitter::Slot().Value(0.17F)
				[
					MakeWorkspacePanel(LOCTEXT("Structure", "Profile Structure"), FText::GetEmpty(), MakeProfileStructure())
				]
				+ SSplitter::Slot().Value(0.56F)
				[
					MakeWorkspacePanel(LOCTEXT("Details", "Details"), FText::GetEmpty(), Form)
				]
				+ SSplitter::Slot().Value(0.27F)
				[
					MakeWorkspacePanel(LOCTEXT("Preview", "Decision Preview"), LOCTEXT("SampleInputs", "Sample inputs"), MakeDecisionPreview())
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(20.0F, 8.0F)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0F).VAlign(VAlign_Center)
				[
					SNew(STextBlock).Text_Lambda([this]
					{
						const UNexusUtilityProfile* Asset = Profile.Get();
						return Asset ? FText::Format(LOCTEXT("ProfileCounts", "{0} facts / {1} buckets / {2} options"),
							FText::AsNumber(Asset->Facts.Num()), FText::AsNumber(Asset->Buckets.Num()), FText::AsNumber(Asset->Options.Num()))
							: FText::GetEmpty();
					})
					.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SCheckBox)
					.IsChecked_Lambda([this] { return bUseUtilityMotion ? ECheckBoxState::Unchecked : ECheckBoxState::Checked; })
					.OnCheckStateChanged_Lambda([this](ECheckBoxState State)
					{
						bUseUtilityMotion = State != ECheckBoxState::Checked;
						SetNavigationMotionEnabled(bUseUtilityMotion);
					})
					.ToolTipText(LOCTEXT("ReduceMotionHint", "Show changes and scroll to an item immediately."))
					[
						SNew(STextBlock).Text(LOCTEXT("ReduceMotion", "Reduce motion"))
					]
				]
			]
		]
	];
	AuthoringGenerator.Reset();
	bAuthoringRefreshQueued = false;
	RequestAuthoringForm();
	if (bResumeCook)
	{
		QueueAuthoringCook();
	}
	return Tab;
}

TSharedRef<SDockTab> FUtilityAssetToolkit::SpawnFixtures(const FSpawnTabArgs&)
{
	FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FixtureDetails = Properties.CreateDetailView(FDetailsViewArgs{});
	FixtureDetails->SetObject(FixtureSet.Get());
	FixtureDetails->OnFinishedChangingProperties().AddSP(this, &FUtilityAssetToolkit::HandleFixtureChanged);
	return SNew(SDockTab).TabRole(ETabRole::PanelTab)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(10.0F)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("FixtureAuthoringHelp", "Fixtures are saved inputs and expected results. Select a Fixture Set in Decision Preview to edit it here."))
			.AutoWrapText(true)
		]
		+ SVerticalBox::Slot().FillHeight(1.0F)[FixtureDetails.ToSharedRef()]
	];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeDecisionPreview()
{
	FPropertyEditorModule& Properties = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs DetailArgs;
	DetailArgs.bShowObjectLabel = false;
	DetailArgs.bAllowSearch = false;
	DraftDetails = Properties.CreateDetailView(DetailArgs);
	DraftDetails->SetObject(Draft.Get());
	DraftDetails->OnFinishedChangingProperties().AddSP(this, &FUtilityAssetToolkit::HandleDraftChanged);

	const TSharedRef<SWidget> Preview = SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(15.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 8.0F)[MakeFixtureSelector()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 10.0F)
			[
				SNew(SBox).MaxDesiredHeight(240.0F)
				.Visibility_Lambda([this] { return bUseFixtureInput ? EVisibility::Collapsed : EVisibility::Visible; })
				[
					SNew(SScrollBox)
					+ SScrollBox::Slot().Padding(0.0F, 0.0F, 7.0F, 0.0F)
					[
						SAssignNew(PreviewFacts, SUtilityPreviewFacts)
						.Profile(Profile.Get()).Draft(Draft.Get())
						.OnChanged(FSimpleDelegate::CreateSP(this, &FUtilityAssetToolkit::HandleManualInputChanged))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.0F, 0.0F, 0.0F, 13.0F)
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::PrimaryButton())
				.Text(LOCTEXT("RunPreview", "Run Preview")).OnClicked(this, &FUtilityAssetToolkit::RunPreview)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 6.0F, 0.0F, 8.0F)[MakePreviewResults()]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 8.0F, 0.0F, 5.0F)
			[
				SNew(SExpandableArea).InitiallyCollapsed(true)
				.Visibility_Lambda([this] { return bUseFixtureInput ? EVisibility::Collapsed : EVisibility::Visible; })
				.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("AdvancedInputs", "Advanced Inputs"))]
				.BodyContent()
				[
					SNew(SBox).HeightOverride(220.0F)[DraftDetails.ToSharedRef()]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 5.0F)[MakeFixtureTools()]
			+ SVerticalBox::Slot().AutoHeight()[MakeLiveControls()]
		];
	RefreshPreviewResults();
	return Preview;
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeFixtureSelector()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 5.0F)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.0F)
			[
				SNew(STextBlock).Text(LOCTEXT("PreviewInput", "Input source"))
				.Font(FAppStyle::GetFontStyle(TEXT("NormalFontBold")))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(STextBlock)
				.Text_Lambda([this]
				{
					const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
					return Set ? FText::FromString(Set->GetName()) : FText::GetEmpty();
				})
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SAssignNew(FixtureCombo, SUtilityChoicePicker)
			.AccessibleText(LOCTEXT("InputSourceLabel", "Decision preview input source"))
			.Placeholder(LOCTEXT("ChooseInputSource", "Choose input source"))
			.CurrentValue_Lambda([this]() -> TOptional<int64> { return bUseFixtureInput ? FixtureIndex : INDEX_NONE; })
			.OnGatherChoices_Lambda([this](TArray<FUtilityPickerChoice>& Choices)
			{
				Choices.Add({INDEX_NONE, LOCTEXT("ManualInputs", "Manual inputs"), FText::GetEmpty()});
				const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
				if (!Set)
				{
					return;
				}
				const bool bReady = HasFitSet();
				for (int32 Index = 0; Index < Set->Fixtures.Num(); ++Index)
				{
					const FNexusUtilityDecisionFixture& Fixture = Set->Fixtures[Index];
					const FText Name = Fixture.Name.IsNone()
						? FText::Format(LOCTEXT("UnnamedFixture", "Fixture {0}"), FText::AsNumber(Index + 1))
						: FText::FromName(Fixture.Name);
					const FText Reason = !bReady ? LOCTEXT("FixtureSetUnready", "Finish configuring the Fixture Set.")
						: Fixture.Id <= 0 ? LOCTEXT("FixtureIdRequired", "Give this fixture a positive ID.") : FText::GetEmpty();
					Choices.Add({Index, Name, Reason});
				}
			})
			.OnChosen_Lambda([this](int64 Choice)
			{
				SelectFixture(static_cast<int32>(Choice));
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 5.0F, 0.0F, 0.0F)
		[
			SNew(SExpandableArea).InitiallyCollapsed(true)
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("FixtureSetLabel", "Choose Fixture Set"))]
			.BodyContent()
			[
				SNew(SObjectPropertyEntryBox)
				.AllowedClass(UNexusUtilityFixtureSet::StaticClass())
				.ObjectPath(this, &FUtilityAssetToolkit::GetFixtureSetPath)
				.OnObjectChanged(this, &FUtilityAssetToolkit::SelectFixtureSet)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 4.0F, 0.0F, 0.0F)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			.Visibility_Lambda([this] { return FixtureSet.IsValid() && !HasFixture() ? EVisibility::Visible : EVisibility::Collapsed; })
			.Text_Lambda([this]
			{
				const UNexusUtilityFixtureSet* Set = FixtureSet.Get();
				if (!Set)
				{
					return FText::GetEmpty();
				}
				if (Set->Profile.Get() != Profile.Get())
				{
					return LOCTEXT("FixtureProfileHint", "Assign this profile in the Fixture Set tab.");
				}
				if (Set->SetId <= 0 || Set->Fixtures.IsEmpty())
				{
					return LOCTEXT("FixtureSetupHint", "Give the set a positive ID and add a fixture in the Fixture Set tab.");
				}
				return LOCTEXT("FixtureIdHint", "Give the selected fixture a positive ID in the Fixture Set tab.");
			})
		];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeFixtureTools()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SExpandableArea).InitiallyCollapsed(true)
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("FixtureTools", "Fixture Tools and Weight Fitting"))]
			.BodyContent()
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(5.0F, 5.0F))
				+ SWrapBox::Slot()
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("CopyFixture", "Copy Fixture to Inputs"))
					.OnClicked(this, &FUtilityAssetToolkit::LoadFixtureInput).IsEnabled(this, &FUtilityAssetToolkit::HasFixture)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("RunFixtures", "Run Fixture Set"))
					.OnClicked(this, &FUtilityAssetToolkit::RunFixtures).IsEnabled(this, &FUtilityAssetToolkit::HasFitSet)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("FitWeights", "Fit Weights"))
					.OnClicked(this, &FUtilityAssetToolkit::FitWeights).IsEnabled(this, &FUtilityAssetToolkit::HasFitSet)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("ApplyFit", "Apply Proposal"))
					.OnClicked(this, &FUtilityAssetToolkit::ApplyFit).IsEnabled(this, &FUtilityAssetToolkit::CanApply)
				]
			]
		];
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakeLiveControls()
{
	return SNew(SExpandableArea).InitiallyCollapsed(true)
		.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("LiveCapture", "Live Capture"))]
		.BodyContent()
		[
			SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(5.0F, 5.0F))
			+ SWrapBox::Slot()
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("RecordLive", "Record Selected Agent"))
				.ToolTipText(LOCTEXT("RecordHelp", "Select one Game or PIE actor using this profile. Record its next scheduled decision."))
				.OnClicked(this, &FUtilityAssetToolkit::RecordLive)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("FreezeLive", "Freeze Capture")).OnClicked(this, &FUtilityAssetToolkit::FreezeLive)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("TweakFrozen", "Tweak Input"))
				.OnClicked(this, &FUtilityAssetToolkit::TweakFrozen).IsEnabled(this, &FUtilityAssetToolkit::HasFrozen)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button()).Text(LOCTEXT("ReplayFrozen", "Replay Capture"))
				.OnClicked(this, &FUtilityAssetToolkit::ReplayFrozen).IsEnabled(this, &FUtilityAssetToolkit::HasFrozen)
			]
		];
}
}

#undef LOCTEXT_NAMESPACE
