#pragma once

#include "Utility/UtilityEditorPresentation.h"

namespace Nexus::Utility
{
struct FUtilityEditorNavigationItem
{
	FUtilityEditorNavigationItem(EUtilityEditorItemKind InKind, int32 InIndex, int32 InId, FName InName,
		FText InLabel, FText InHint, FText InMeta = FText::GetEmpty())
		: Kind(InKind), Index(InIndex), Id(InId), Name(InName), Label(MoveTemp(InLabel)), Hint(MoveTemp(InHint)), Meta(MoveTemp(InMeta)),
		  SearchText(Label.ToString() + FString::Printf(TEXT(" %d"), Id)),
		  bIsOption(InKind == EUtilityEditorItemKind::Option && InIndex != INDEX_NONE)
	{
	}

	EUtilityEditorItemKind Kind;
	int32 Index;
	int32 Id;
	FName Name;
	FText Label;
	FText Hint;
	FText Meta;
	FString SearchText;
	bool bIsOption;
};
}
