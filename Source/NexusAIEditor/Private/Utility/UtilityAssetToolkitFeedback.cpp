#include "UtilityAssetToolkit.h"
#include "UtilityEditorStyle.h"
#include "Widgets/Docking/SDockTab.h"

namespace Nexus::Utility
{
FSlateColor FUtilityAssetToolkit::GetStatusColor() const
{
	switch (StatusTone)
	{
	case EStatusTone::Success: return FUtilityEditorStyle::Color(TEXT("Success"));
	case EStatusTone::Warning: return FUtilityEditorStyle::Color(TEXT("Warning"));
	case EStatusTone::Error: return FUtilityEditorStyle::Color(TEXT("Error"));
	default: return FUtilityEditorStyle::Color(TEXT("Muted"));
	}
}

void FUtilityAssetToolkit::SetStatus(FText Message, EStatusTone Tone)
{
	Status = MoveTemp(Message);
	StatusTone = Tone;
	StatusTarget.Reset();
	StatusTargetField = NAME_None;
	bStatusTargetsFixtureSet = false;
}

FReply FUtilityAssetToolkit::RevealStatusTarget()
{
	if (bStatusTargetsFixtureSet && GetTabManager())
	{
		GetTabManager()->TryInvokeTab(FixtureTab);
		return FReply::Handled();
	}
	if (StatusTarget)
	{
		RevealNavigationItem(StatusTarget, StatusTargetField);
		return FReply::Handled();
	}
	return JumpToValidationField();
}
}
