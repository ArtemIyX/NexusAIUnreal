#include "UtilityAssetToolkit.h"
#include "UtilityEditorStyle.h"
#include "Widgets/Docking/SDockTab.h"

namespace Nexus::Utility
{
bool FUtilityAssetToolkit::ShowsValidationIssue() const
{
	return !ValidationDiagnostic.Message.IsEmpty() && !StatusTarget && !bStatusTargetsFixtureSet;
}

FUtilityAssetToolkit::EStatusTone FUtilityAssetToolkit::GetHeaderTone() const
{
	return ShowsValidationIssue() ? EStatusTone::Error : StatusTone;
}

FText FUtilityAssetToolkit::GetHeaderTitle() const
{
	if (ShowsValidationIssue())
	{
		return ValidationTitle;
	}
	if (bAuthoringCookPending && StatusTone == EStatusTone::Warning && !StatusTarget && !bStatusTargetsFixtureSet)
	{
		return NSLOCTEXT("NexusUtility", "CheckingProfile", "Checking profile");
	}
	if (StatusTone == EStatusTone::Success && Cooked && !bCookedCurveStale)
	{
		return NSLOCTEXT("NexusUtility", "ValidProfile", "Profile valid");
	}
	return NSLOCTEXT("NexusUtility", "ProfileStatus", "Profile status");
}

FText FUtilityAssetToolkit::GetHeaderDetail() const
{
	return ShowsValidationIssue() ? ValidationDiagnostic.Message : GetStatus();
}

FText FUtilityAssetToolkit::GetHeaderAction() const
{
	if (StatusTarget || bStatusTargetsFixtureSet)
	{
		return NSLOCTEXT("NexusUtility", "ShowReference", "Show reference");
	}
	return ShowsValidationIssue() ? ValidationAction : FText::GetEmpty();
}

FSlateColor FUtilityAssetToolkit::GetStatusColor() const
{
	switch (GetHeaderTone())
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
