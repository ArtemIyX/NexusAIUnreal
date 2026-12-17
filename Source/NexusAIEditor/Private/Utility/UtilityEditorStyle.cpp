#include "UtilityEditorStyle.h"

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateImageBrush.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/Paths.h"
#include "Spatial/NexusSpatialQuery.h"
#include "Spatial/NexusSpatialQueryProgram.h"
#include "Utility/NexusUtilityFixtureSet.h"
#include "Utility/NexusUtilityProfile.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Styling/AppStyle.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Styling/SlateTypes.h"

namespace Nexus::Utility
{
TSharedPtr<FSlateStyleSet> FUtilityEditorStyle::Style;

void FUtilityEditorStyle::Register()
{
	if (Style)
	{
		return;
	}

	Style = MakeShared<FSlateStyleSet>(TEXT("Nexus.UtilityEditor"));
	Style->SetParentStyleName(FAppStyle::GetAppStyleSetName());

	if (const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("NexusAI")))
	{
		const auto RegisterAssetIcon = [&Plugin](const UClass& AssetClass, const TCHAR* FileName)
		{
			const FString ImagePath = FPaths::Combine(Plugin->GetBaseDir(), TEXT("Resources"), FileName);
			const FString ClassName = AssetClass.GetName();
			Style->Set(FName(*(TEXT("ClassIcon.") + ClassName)), new FSlateVectorImageBrush(ImagePath, FVector2D(16.0, 16.0)));
			Style->Set(FName(*(TEXT("ClassThumbnail.") + ClassName)), new FSlateVectorImageBrush(ImagePath, FVector2D(64.0, 64.0)));
		};
		RegisterAssetIcon(*UNexusUtilityProfile::StaticClass(), TEXT("UtilityProfile.svg"));
		RegisterAssetIcon(*UNexusUtilityFixtureSet::StaticClass(), TEXT("UtilityFixtureSet.svg"));
		RegisterAssetIcon(*UNexusSpatialQuery::StaticClass(), TEXT("SpatialQuery.svg"));
		RegisterAssetIcon(*UNexusSpatialQueryProgram::StaticClass(), TEXT("CustomSpatialQuery.svg"));
	}

	struct FSurface
	{
		FName Name;
		FColor Color;
	};
	const FSurface Surfaces[] = {
		{TEXT("Canvas"), FColor(23, 25, 32)},
		{TEXT("Chrome"), FColor(32, 35, 44)},
		{TEXT("CategoryHeader"), FColor(17, 19, 26)},
		{TEXT("Panel"), FColor(37, 40, 50)},
		{TEXT("Field"), FColor(25, 28, 36)},
		{TEXT("Selection"), FColor(52, 48, 75)},
		{TEXT("Outline"), FColor(54, 59, 73)},
		{TEXT("SuccessPanel"), FColor(37, 52, 46)},
		{TEXT("ValidationPanel"), FColor(48, 35, 33)},
		{TEXT("ImportWarningPanel"), FColor(52, 40, 32)}
	};
	for (const FSurface& Surface : Surfaces)
	{
		const FLinearColor Color = FLinearColor::FromSRGBColor(Surface.Color);
		Style->Set(Surface.Name, Color);
		Style->Set(Surface.Name, new FSlateColorBrush(Color));
	}

	const FLinearColor Accent = FLinearColor::FromSRGBColor(FColor(185, 166, 255));
	Style->Set(TEXT("Accent"), Accent);
	Style->Set(TEXT("Focus"), Accent);
	Style->Set(TEXT("Text"), FLinearColor::FromSRGBColor(FColor(238, 240, 246)));
	Style->Set(TEXT("Muted"), FLinearColor::FromSRGBColor(FColor(174, 182, 200)));
	Style->Set(TEXT("Grid"), FLinearColor::FromSRGBColor(FColor(54, 59, 73)));
	Style->Set(TEXT("Success"), FLinearColor::FromSRGBColor(FColor(124, 221, 171)));
	Style->Set(TEXT("Warning"), FLinearColor::FromSRGBColor(FColor(246, 197, 128)));
	Style->Set(TEXT("Error"), FLinearColor::FromSRGBColor(FColor(255, 172, 165)));
	Style->Set(TEXT("ChartMarker"), new FSlateRoundedBoxBrush(Accent));

	constexpr float ButtonRadius = 4.0F;
	const FLinearColor Foreground = FLinearColor::FromSRGBColor(FColor(29, 21, 53));
	FButtonStyle Button = FAppStyle::GetWidgetStyle<FButtonStyle>(TEXT("Button"));
	Button.SetNormal(FSlateRoundedBoxBrush(Accent, ButtonRadius))
		.SetHovered(FSlateRoundedBoxBrush(FLinearColor::FromSRGBColor(FColor(209, 197, 255)), ButtonRadius))
		.SetPressed(FSlateRoundedBoxBrush(FLinearColor::FromSRGBColor(FColor(156, 137, 231)), ButtonRadius))
		.SetNormalForeground(Foreground)
		.SetHoveredForeground(Foreground)
		.SetPressedForeground(Foreground);
	Style->Set(TEXT("PrimaryButton"), Button);

	const FLinearColor Line = Style->GetColor(TEXT("Outline"));
	const FLinearColor FieldColor = Style->GetColor(TEXT("Field"));
	const FLinearColor Hover = FLinearColor::FromSRGBColor(FColor(48, 52, 66));
	const FSlateRoundedBoxBrush RestingField(FieldColor, ButtonRadius, Line, 1.0F);
	const FSlateRoundedBoxBrush FocusedField(FieldColor, ButtonRadius, Accent, 1.0F);
	FButtonStyle Secondary = FAppStyle::GetWidgetStyle<FButtonStyle>(TEXT("Button"));
	Secondary.SetNormal(RestingField)
		.SetHovered(FSlateRoundedBoxBrush(Hover, ButtonRadius, Line, 1.0F))
		.SetPressed(FocusedField)
		.SetNormalPadding(FMargin(9.0F, 5.0F))
		.SetPressedPadding(FMargin(9.0F, 5.0F));
	Style->Set(TEXT("SecondaryButton"), Secondary);

	const FLinearColor DangerText = Style->GetColor(TEXT("Error"));
	Style->Set(TEXT("ValidationField"), new FSlateRoundedBoxBrush(Style->GetColor(TEXT("ValidationPanel")), ButtonRadius,
		FLinearColor::FromSRGBColor(FColor(148, 84, 71)), 1.0F));
	const FLinearColor DangerSurface = FLinearColor::FromSRGBColor(FColor(62, 33, 39));
	const FLinearColor DangerHover = FLinearColor::FromSRGBColor(FColor(87, 43, 48));
	FButtonStyle Danger = Secondary;
	Danger.SetNormal(FSlateRoundedBoxBrush(DangerSurface, ButtonRadius))
		.SetHovered(FSlateRoundedBoxBrush(DangerHover, ButtonRadius, DangerText, 1.0F))
		.SetPressed(FSlateRoundedBoxBrush(DangerSurface, ButtonRadius, DangerText, 1.0F))
		.SetNormalForeground(DangerText).SetHoveredForeground(DangerText).SetPressedForeground(DangerText);
	Style->Set(TEXT("DangerButton"), Danger);

	FEditableTextBoxStyle Edit = FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>(TEXT("NormalEditableTextBox"));
	Edit.SetBackgroundImageNormal(RestingField)
		.SetBackgroundImageHovered(RestingField)
		.SetBackgroundImageFocused(FocusedField)
		.SetBackgroundImageReadOnly(RestingField)
		.SetPadding(FMargin(8.0F, 5.0F));
	Style->Set(TEXT("EditField"), Edit);
	FSearchBoxStyle SearchStyle = FAppStyle::GetWidgetStyle<FSearchBoxStyle>(TEXT("SearchBox"));
	SearchStyle.SetTextBoxStyle(Edit);
	Style->Set(TEXT("StructureSearch"), SearchStyle);

	const FSlateRoundedBoxBrush Selected(Style->GetColor(TEXT("Selection")), ButtonRadius,
		FLinearColor::FromSRGBColor(FColor(92, 77, 128)), 1.0F);
	const FSlateRoundedBoxBrush Focused(FLinearColor::Transparent, ButtonRadius, Accent, 1.0F);
	FTableRowStyle ListRow = FAppStyle::GetWidgetStyle<FTableRowStyle>(TEXT("TableView.Row"));
	ListRow.SetEvenRowBackgroundBrush(FSlateNoResource()).SetOddRowBackgroundBrush(FSlateNoResource())
		.SetEvenRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(Hover, ButtonRadius))
		.SetOddRowBackgroundHoveredBrush(FSlateRoundedBoxBrush(Hover, ButtonRadius))
		.SetActiveBrush(Selected).SetActiveHoveredBrush(Selected)
		.SetInactiveBrush(Selected).SetInactiveHoveredBrush(Selected)
		.SetSelectorFocusedBrush(Focused)
		.SetTextColor(Style->GetColor(TEXT("Text"))).SetSelectedTextColor(Accent);
	Style->Set(TEXT("StructureRow"), ListRow);
	FSlateFontInfo Title = FAppStyle::GetFontStyle(TEXT("NormalFontBold"));
	Title.Size = 20;
	Style->Set(TEXT("AssetTitle"), Title);
	Title.Size = 19;
	Style->Set(TEXT("ItemTitle"), Title);
	FSlateStyleRegistry::RegisterSlateStyle(*Style);
}

void FUtilityEditorStyle::Unregister()
{
	if (Style)
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*Style);
		Style.Reset();
	}
}

const ISlateStyle& FUtilityEditorStyle::Get()
{
	return Style ? *Style : FAppStyle::Get();
}

const FSlateBrush* FUtilityEditorStyle::Brush(FName Name)
{
	return Get().GetOptionalBrush(Name, nullptr, FAppStyle::GetBrush(TEXT("Brushes.Panel")));
}

const FLinearColor& FUtilityEditorStyle::Color(FName Name)
{
	return Get().GetColor(Name);
}

const FButtonStyle* FUtilityEditorStyle::PrimaryButton()
{
	return Style ? &Style->GetWidgetStyle<FButtonStyle>(TEXT("PrimaryButton"))
		: &FAppStyle::GetWidgetStyle<FButtonStyle>(TEXT("Button"));
}

const FButtonStyle* FUtilityEditorStyle::Button()
{
	return &Get().GetWidgetStyle<FButtonStyle>(TEXT("SecondaryButton"));
}

const FButtonStyle* FUtilityEditorStyle::DangerButton()
{
	return &Get().GetWidgetStyle<FButtonStyle>(TEXT("DangerButton"));
}

const FEditableTextBoxStyle* FUtilityEditorStyle::Field()
{
	return &Get().GetWidgetStyle<FEditableTextBoxStyle>(TEXT("EditField"));
}

const FSearchBoxStyle* FUtilityEditorStyle::Search()
{
	return &Get().GetWidgetStyle<FSearchBoxStyle>(TEXT("StructureSearch"));
}

const FTableRowStyle* FUtilityEditorStyle::Row()
{
	return &Get().GetWidgetStyle<FTableRowStyle>(TEXT("StructureRow"));
}

FSlateFontInfo FUtilityEditorStyle::Font(FName Name)
{
	return Get().GetFontStyle(Name);
}
}
