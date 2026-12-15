#pragma once

#include "CoreMinimal.h"

class FSlateStyleSet;
class ISlateStyle;
struct FEditableTextBoxStyle;
struct FSearchBoxStyle;
struct FTableRowStyle;
struct FSlateFontInfo;
struct FButtonStyle;
struct FSlateBrush;

namespace Nexus::Utility
{
class FUtilityEditorStyle
{
public:
	static void Register();
	static void Unregister();

	[[nodiscard]] static const ISlateStyle& Get();
	[[nodiscard]] static const FSlateBrush* Brush(FName Name);
	[[nodiscard]] static const FLinearColor& Color(FName Name);
	[[nodiscard]] static const FButtonStyle* PrimaryButton();
	[[nodiscard]] static const FButtonStyle* Button();
	[[nodiscard]] static const FButtonStyle* DangerButton();
	[[nodiscard]] static const FEditableTextBoxStyle* Field();
	[[nodiscard]] static const FSearchBoxStyle* Search();
	[[nodiscard]] static const FTableRowStyle* Row();
	[[nodiscard]] static FSlateFontInfo Font(FName Name);

private:
	static TSharedPtr<FSlateStyleSet> Style;
};
}
