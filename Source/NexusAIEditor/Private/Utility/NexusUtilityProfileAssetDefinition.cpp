#include "NexusUtilityProfileAssetDefinition.h"
#include "NexusAIAssetCategory.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/UtilityEditorSession.h"

FText UNexusUtilityProfileAssetDefinition::GetAssetDisplayName() const
{
	return NSLOCTEXT("NexusUtility", "ProfileAssetType", "Utility Profile");
}

TSoftClassPtr<UObject> UNexusUtilityProfileAssetDefinition::GetAssetClass() const
{
	return UNexusUtilityProfile::StaticClass();
}

FLinearColor UNexusUtilityProfileAssetDefinition::GetAssetColor() const
{
	return {0.18F, 0.62F, 0.74F};
}

TConstArrayView<FAssetCategoryPath> UNexusUtilityProfileAssetDefinition::GetAssetCategories() const
{
	return GetNexusAIAssetCategories();
}

FAssetOpenSupport UNexusUtilityProfileAssetDefinition::GetAssetOpenSupport(const FAssetOpenSupportArgs& Args) const
{
	return {Args.OpenMethod, Args.OpenMethod == EAssetOpenMethod::Edit && Nexus::Utility::FUtilityEditorSession::CanOpenToolkit()};
}

EAssetCommandResult UNexusUtilityProfileAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (!GetAssetOpenSupport(OpenArgs.OpenMethod).IsSupported)
	{
		return EAssetCommandResult::Unhandled;
	}
	bool bOpened = false;
	for (UNexusUtilityProfile* Profile : OpenArgs.LoadObjects<UNexusUtilityProfile>())
	{
		bOpened |= IsValid(Profile) && Nexus::Utility::FUtilityEditorSession::Open(*Profile);
	}
	return bOpened ? EAssetCommandResult::Handled : EAssetCommandResult::Unhandled;
}
