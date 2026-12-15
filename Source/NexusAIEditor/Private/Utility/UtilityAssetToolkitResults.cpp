#include "UtilityAssetToolkit.h"
#include "UtilityEditorStyle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "NexusUtilityPreview"

namespace Nexus::Utility
{
namespace
{
FText ScoreText(const TOptional<double>& Score)
{
	if (!Score.IsSet())
	{
		return LOCTEXT("NoScore", "—");
	}
	FNumberFormattingOptions Format;
	Format.MinimumFractionalDigits = 2;
	Format.MaximumFractionalDigits = 4;
	return FText::AsNumber(Score.GetValue(), &Format);
}
}

TSharedRef<SWidget> FUtilityAssetToolkit::MakePreviewResults()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 2.0F, 0.0F, 6.0F)
		[
			SNew(STextBlock).Text(LOCTEXT("ResultHeading", "Preview Result")).Font(FAppStyle::GetFontStyle("HeadingSmall"))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 6.0F)
		[
			SNew(STextBlock)
			.Text(LOCTEXT("StaleResult", "Showing the previous result. Run Preview to update it."))
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Warning"))).AutoWrapText(true)
			.Visibility_Lambda([this] { return bPreviewStale ? EVisibility::Visible : EVisibility::Collapsed; })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 6.0F)
		[
			SNew(STextBlock)
			.Text_Lambda([this] { return PreviewIssue; })
			.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Error"))).AutoWrapText(true)
			.Visibility_Lambda([this] { return PreviewIssue.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible; })
		]
		+ SVerticalBox::Slot().AutoHeight()[SAssignNew(PreviewRows, SVerticalBox)]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 6.0F, 0.0F, 0.0F)
		[
			SNew(SExpandableArea).InitiallyCollapsed(true)
			.Visibility_Lambda([this] { return PreviewOutput.IsSet() ? EVisibility::Visible : EVisibility::Collapsed; })
			.HeaderContent()[SNew(STextBlock).Text(LOCTEXT("DecisionDetails", "Decision Details"))]
			.BodyContent()
			[
				SNew(SBox).MaxDesiredHeight(260.0F)
				[
					SAssignNew(DecisionDetails, SMultiLineEditableTextBox).IsReadOnly(true).Text(FText::FromString(ResultText))
				]
			]
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).MaxDesiredHeight(300.0F)
			.Visibility_Lambda([this]
			{
				return !PreviewOutput.IsSet() && !ResultText.IsEmpty() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[
				SAssignNew(Results, SMultiLineEditableTextBox).IsReadOnly(true).Text(FText::FromString(ResultText))
			]
		];
}

void FUtilityAssetToolkit::RefreshPreviewResults()
{
	if (!PreviewRows)
	{
		return;
	}
	PreviewRows->ClearChildren();
	if (!PreviewOutput)
	{
		if (ResultText.IsEmpty())
		{
			PreviewRows->AddSlot().AutoHeight()
			[
				SNew(STextBlock).Text(LOCTEXT("EmptyResult", "Run a preview to see what the profile selects and why."))
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted"))).AutoWrapText(true)
			];
		}
		return;
	}

	const FUtilityEditorPreviewView& View = PreviewOutput.GetValue();
	const bool bPassed = View.Outcome == EUtilityFixtureOutcome::Passed;
	PreviewRows->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 8.0F)
	[
		SNew(SBorder)
		.BorderImage(FUtilityEditorStyle::Brush(bPassed ? TEXT("SuccessPanel") : TEXT("Panel")))
		.Padding(9.0F)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 4.0F)
			[
				SNew(STextBlock).Text(View.Status).AutoWrapText(true)
				.ColorAndOpacity(FUtilityEditorStyle::Color(bPassed ? TEXT("Success") : TEXT("Warning")))
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0F).Padding(0.0F, 0.0F, 6.0F, 0.0F)
				[
					SNew(STextBlock).Text(View.Winner).Font(FAppStyle::GetFontStyle("HeadingSmall")).AutoWrapText(true)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(STextBlock).Text(View.WinnerScore.IsSet() ? ScoreText(View.WinnerScore) : FText::GetEmpty())
					.Font(FAppStyle::GetFontStyle("HeadingSmall"))
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Text(View.WinnerReason).AutoWrapText(true)
				.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
			]
		]
	];

	double ScoreScale = 1.0;
	for (const FUtilityEditorPreviewRow& Row : View.Rows)
	{
		if (Row.Score.IsSet())
		{
			ScoreScale = FMath::Max(ScoreScale, Row.Score.GetValue());
		}
	}
	for (const FUtilityEditorPreviewRow& Row : View.Rows)
	{
		const FText Caption = Row.Bucket.IsEmpty() ? Row.Reason : FText::Format(
			LOCTEXT("BucketAndReason", "{0} · {1}"), Row.Bucket, Row.Reason);
		const FText Name = Row.SubjectId == 0 ? Row.Option : FText::Format(
			LOCTEXT("TargetedOption", "{0} · Target {1}"), Row.Option, FText::AsNumber(Row.SubjectId));
		PreviewRows->AddSlot().AutoHeight().Padding(0.0F, 0.0F, 0.0F, 3.0F)
		[
			SNew(SButton).ButtonStyle(FUtilityEditorStyle::Button())
			.ContentPadding(FMargin(7.0F, 5.0F))
			.ToolTipText(LOCTEXT("RevealOption", "Show this option in Details"))
			.OnClicked(this, &FUtilityAssetToolkit::RevealPreviewOption, Row.OptionId)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0F).Padding(0.0F, 0.0F, 8.0F, 0.0F)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(Name).AutoWrapText(true)
						.ColorAndOpacity(FUtilityEditorStyle::Color(Row.bSelected ? TEXT("Accent") : TEXT("Text")))
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(Caption).AutoWrapText(true)
						.ColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Muted")))
					]
				]
				+ SHorizontalBox::Slot().FillWidth(0.42F).VAlign(VAlign_Center).Padding(0.0F, 0.0F, 5.0F, 0.0F)
				[
					SNew(SBox).HeightOverride(4.0F)
					[
						SNew(SProgressBar)
						.Percent(TOptional<float>(static_cast<float>(FMath::Clamp(Row.Score.Get(0.0) / ScoreScale, 0.0, 1.0))))
						.BackgroundImage(FUtilityEditorStyle::Brush(TEXT("Outline")))
						.FillImage(FAppStyle::GetBrush(TEXT("WhiteBrush")))
						.FillColorAndOpacity(FUtilityEditorStyle::Color(TEXT("Accent")))
					]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
				[
					SNew(SBox).MinDesiredWidth(44.0F).HAlign(HAlign_Right)
					[SNew(STextBlock).Text(ScoreText(Row.Score))]
				]
			]
		];
	}
}
}
#undef LOCTEXT_NAMESPACE