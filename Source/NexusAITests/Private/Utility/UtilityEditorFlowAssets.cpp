#include "UtilityEditorFlowAssets.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "UtilityFixtureVerification.h"
#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "TimerManager.h"
#include "UObject/SavePackage.h"

namespace Nexus::Utility::Tests
{
FUtilityEditorFlowAssets::~FUtilityEditorFlowAssets()
{
	if (GEditor && IsValid(Profile))
	{
		if (UAssetEditorSubsystem* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>())
		{
			Editors->CloseAllEditorsForAsset(Profile);
		}
	}
	if (Mount.IsEmpty())
	{
		return;
	}
	if (GEditor && GEditor->IsTimerManagerValid())
	{
		// Asset validation handles saved packages on the next editor tick and needs the files resolvable.
		FTimerHandle Unmount;
		constexpr float ValidationGraceSeconds = 1.0F;
		GEditor->GetTimerManager()->SetTimer(Unmount, FTimerDelegate::CreateStatic(&FUtilityEditorFlowAssets::ReleaseMount,
			MoveTemp(Mount), MoveTemp(Content)), ValidationGraceSeconds, false);
	}
	else
	{
		ReleaseMount(MoveTemp(Mount), MoveTemp(Content));
	}
}

void FUtilityEditorFlowAssets::ReleaseMount(FString MountPath, FString ContentPath)
{
	FPackageName::UnRegisterMountPoint(MountPath, ContentPath);
}

bool FUtilityEditorFlowAssets::Create()
{
	if (FParse::Param(FCommandLine::Get(), TEXT("WriteUtilityEditorDemo")))
	{
		Root = TEXT("/Game/NexusUtilityEditorDemo/");
	}
	else
	{
		const FString SessionId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		Mount = FString::Printf(TEXT("/UtilityEditorAutomation_%s/"), *SessionId);
		Content = FPaths::ProjectSavedDir() / TEXT("Automation/UtilityEditor") / SessionId + TEXT("/");
		FPackageName::RegisterMountPoint(Mount, Content);
		Root = Mount;
	}
	const FString ProfilePath = Path(TEXT("UtilityProfile"));
	const FString SetPath = Path(TEXT("UtilityFixtures"));
	if (IFileManager::Get().FileExists(*GetFilename(ProfilePath)) || IFileManager::Get().FileExists(*GetFilename(SetPath)))
	{
		return false;
	}
	Profile = NewObject<UNexusUtilityProfile>(CreatePackage(*ProfilePath), TEXT("UtilityProfile"),
		RF_Public | RF_Standalone | RF_Transactional);
	Set = NewObject<UNexusUtilityFixtureSet>(CreatePackage(*SetPath), TEXT("UtilityFixtures"), RF_Public | RF_Standalone);
	if (!IsValid(Profile) || !IsValid(Set))
	{
		return false;
	}
	FUtilityFixtureVerification::AuthorProfile(*Profile);
	LabelProfile(*Profile);
	Set->SetId = 711;
	Set->Profile = Profile;
	FNexusUtilityDecisionFixture& Fixture = Set->Fixtures.Add_GetRef(FUtilityFixtureVerification::Passing(1));
	Fixture.Name = TEXT("Low health · prefer recovery");
	Fixture.Facts.Add({FUtilityFixtureVerification::Health, ENexusUtilityFactType::Float32, ENexusUtilityFactSource::OwnBody, 0.75});
	if (!SaveProfile() || !Save(*Set))
	{
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_EDITOR_ASSETS profile=%s fixtures=%s"), *Profile->GetPathName(), *Set->GetPathName());
	return true;
}

bool FUtilityEditorFlowAssets::SaveProfile() const
{
	return IsValid(Profile) && Save(*Profile);
}

bool FUtilityEditorFlowAssets::Save(UObject& Asset)
{
	const FString Filename = GetFilename(Asset.GetOutermost()->GetName());
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true))
	{
		return false;
	}
	FSavePackageArgs Arguments;
	Arguments.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(Asset.GetOutermost(), &Asset, *Filename, Arguments);
}

FString FUtilityEditorFlowAssets::GetFilename(const FString& PackageName)
{
	return FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
}

FString FUtilityEditorFlowAssets::Path(const TCHAR* Name) const
{
	return Root + Name;
}

bool FUtilityEditorFlowAssets::ReloadProfile()
{
	const FString Package = Path(TEXT("UtilityProfile"));
	const TWeakObjectPtr<UNexusUtilityProfile> Original(Profile);
	const TArray<UPackage*> ToUnload{Profile->GetOutermost()};
	Profile = nullptr;
	if (!UPackageTools::UnloadPackages(ToUnload) || Original.IsValid())
	{
		return false;
	}
	Profile = LoadObject<UNexusUtilityProfile>(nullptr, *(Package + TEXT(".UtilityProfile")));
	return IsValid(Profile) && Set->Profile.Get() == Profile;
}

bool FUtilityEditorFlowAssets::OpenToolkit() const
{
	if (!IsValid(Profile) || !IsValid(Set))
	{
		return false;
	}
	if (!FApp::CanEverRender())
	{
		return RejectsToolkit(*Profile) && RejectsToolkit(*Set);
	}
	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	if (!Editors || !Editors->OpenEditorForAsset(Set, EToolkitMode::Standalone, {}, false))
	{
		return false;
	}
	const IAssetEditorInstance* Editor = Editors->FindEditorForAsset(Set, false);
	return Editor && Editor->GetEditorName() == FName(TEXT("NexusUtilityEditor"));
}

bool FUtilityEditorFlowAssets::RejectsToolkit(UObject& Asset)
{
	const UAssetDefinitionRegistry* Registry = UAssetDefinitionRegistry::Get();
	const UAssetDefinition* Definition = Registry ? Registry->GetAssetDefinitionForClass(Asset.GetClass()) : nullptr;
	if (!Definition)
	{
		return false;
	}
	const FAssetData Assets[]{FAssetData(&Asset)};
	FAssetOpenArgs Open;
	Open.OpenMethod = EAssetOpenMethod::Edit;
	Open.Assets = Assets;
	UAssetEditorSubsystem* Editors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	return Definition->OpenAssets(Open) == EAssetCommandResult::Unhandled
		&& !Definition->GetAssetOpenSupport(Open.OpenMethod).IsSupported
		&& Editors && !Editors->CanOpenEditorForAsset(&Asset, EAssetTypeActivationOpenedMethod::Edit, nullptr)
		&& !Editors->FindEditorForAsset(&Asset, false);
}

void FUtilityEditorFlowAssets::LabelProfile(UNexusUtilityProfile& Asset)
{
	Asset.ProfileId = 710;
	Asset.Buckets[0].Name = TEXT("Own Body");
	Asset.Buckets[1].Name = TEXT("Fallback");
	Asset.Options[0].Name = TEXT("Recover");
	Asset.Options[1].Name = TEXT("Inspect");
	Asset.Options[2].Name = TEXT("Rest");
	Asset.Options[3].Name = TEXT("Idle");
	Asset.Options[2].Weight = 1.0F;
}
}
#endif
