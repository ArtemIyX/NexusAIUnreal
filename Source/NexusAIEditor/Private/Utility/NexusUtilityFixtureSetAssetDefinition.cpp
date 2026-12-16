#include "NexusUtilityFixtureSetAssetDefinition.h"
#include "NexusAIAssetCategory.h"
#include "Utility/NexusUtilityFixtureSet.h"
#include "Utility/NexusUtilityProfile.h"
#include "Utility/UtilityEditorSession.h"

FText UNexusUtilityFixtureSetAssetDefinition::GetAssetDisplayName() const
{
	return NSLOCTEXT("NexusUtility", "FixtureSetAssetType", "Utility Fixture Set");
}

TSoftClassPtr<UObject> UNexusUtilityFixtureSetAssetDefinition::GetAssetClass() const
{
	return UNexusUtilityFixtureSet::StaticClass();
}

FLinearColor UNexusUtilityFixtureSetAssetDefinition::GetAssetColor() const
{
	return {0.44F, 0.62F, 0.33F};
}

TConstArrayView<FAssetCategoryPath> UNexusUtilityFixtureSetAssetDefinition::GetAssetCategories() const
{
	return GetNexusAIAssetCategories();
}

FAssetOpenSupport UNexusUtilityFixtureSetAssetDefinition::GetAssetOpenSupport(const FAssetOpenSupportArgs& Args) const
{
	return {Args.OpenMethod, Args.OpenMethod == EAssetOpenMethod::Edit && Nexus::Utility::FUtilityEditorSession::CanOpenToolkit()};
}

EAssetCommandResult UNexusUtilityFixtureSetAssetDefinition::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	if (!GetAssetOpenSupport(OpenArgs.OpenMethod).IsSupported)
	{
		return EAssetCommandResult::Unhandled;
	}
	bool bOpened = false;
	for (UNexusUtilityFixtureSet* Set : OpenArgs.LoadObjects<UNexusUtilityFixtureSet>())
	{
		UNexusUtilityProfile* Profile = IsValid(Set) ? Set->Profile.LoadSynchronous() : nullptr;
		bOpened |= IsValid(Profile) && Nexus::Utility::FUtilityEditorSession::Open(*Profile, Set);
	}
	return bOpened ? EAssetCommandResult::Handled : Super::OpenAssets(OpenArgs);
}
