#include "UtilityAssetIntegration.h"

#if WITH_EDITOR
#include "Utility/NexusUtilityAgentComponent.h"
#include "Utility/NexusUtilityProfile.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"
#include "UObject/GarbageCollection.h"

namespace Nexus::Utility::Tests
{
namespace
{
bool InspectReferences(UObject& Object, int32& NativeReferences, int32& SoftReferences)
{
	bool bValid = !Object.GetClass()->GetPathName().Contains(TEXT("NexusUtilityWorldSubsystem"));
	for (TFieldIterator<FProperty> Iterator(Object.GetClass()); Iterator; ++Iterator)
	{
		for (int32 Index = 0; Index < Iterator->ArrayDim; ++Index)
		{
			const void* Address = Iterator->ContainerPtrToValuePtr<void>(&Object, Index);
			if (const FObjectPropertyBase* Property = CastField<FObjectPropertyBase>(*Iterator))
			{
				if (const UObject* Referenced = Property->GetObjectPropertyValue(Address))
				{
					++NativeReferences;
					bValid &= !Referenced->GetClass()->GetPathName().Contains(TEXT("NexusUtilityWorldSubsystem"));
				}
			}
			if (const FSoftObjectProperty* Property = CastField<FSoftObjectProperty>(*Iterator))
			{
				const FString Path = Property->GetPropertyValue(Address).ToSoftObjectPath().ToString();
				if (!Path.IsEmpty())
				{
					++SoftReferences;
					bValid &= !Path.Contains(TEXT("NexusUtilityWorldSubsystem"));
				}
			}
		}
	}
	return bValid;
}

bool SaveOwned(UObject& Object, const FString& Filename)
{
	if (IFileManager::Get().FileExists(*Filename)
		|| !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true))
	{
		return false;
	}
	FSavePackageArgs Arguments;
	Arguments.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(Object.GetOutermost(), &Object, *Filename, Arguments);
}
}

FUtilityAssetWorldScope::FUtilityAssetWorldScope()
{
	for (TObjectIterator<UWorld> Iterator; Iterator; ++Iterator)
	{
		ExistingWorlds.Add(FObjectKey(*Iterator));
	}
}

FUtilityAssetWorldScope::~FUtilityAssetWorldScope()
{
	Cleanup();
}

bool FUtilityAssetWorldScope::WasPresent(const UWorld& World) const
{
	return ExistingWorlds.Contains(FObjectKey(&World));
}

void FUtilityAssetWorldScope::Cleanup()
{
	if (bCleaned)
	{
		return;
	}
	bCleaned = true;
	TArray<UWorld*> LoadedWorlds;
	for (TObjectIterator<UWorld> Iterator; Iterator; ++Iterator)
	{
		UWorld* World = *Iterator;
		if (!WasPresent(*World) && !World->IsTemplate() && !World->HasBegunPlay()
			&& !World->IsGameWorld() && (!GEngine || !GEngine->GetWorldContextFromWorld(World))
			&& (World->IsInitialized() || World->GetSubsystemArrayCopy<UWorldSubsystem>().Num() != 0))
		{
			LoadedWorlds.Add(World);
		}
	}
	for (UWorld* World : LoadedWorlds)
	{
		// Subsystems must deinitialize before GC can visit them independently of their owning world.
		UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_AUDIT_WORLD_CLEANUP world=%s initialized=%d"),
			*World->GetPathName(), World->IsInitialized());
		World->DestroyWorld(false);
	}
}

namespace
{
bool AuditUtilityRoots(const TArray<FString>& Roots, bool bPluginMounted)
{
	FUtilityAssetWorldScope LoadedWorlds;
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous(Roots, true);
	FARFilter Filter;
	Filter.bRecursivePaths = true;
	for (const FString& Root : Roots)
	{
		Filter.PackagePaths.Add(FName(Root));
	}
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	TSet<FName> Packages;
	int32 Blueprints = 0;
	int32 Templates = 0;
	int32 NativeReferences = 0;
	int32 SoftReferences = 0;
	int32 Dependencies = 0;
	bool bValid = true;
	for (const FAssetData& Asset : Assets)
	{
		Packages.Add(Asset.PackageName);
		UObject* Object = Asset.GetAsset();
		if (!Object)
		{
			UE_LOG(LogTemp, Error, TEXT("NEXUS_UTILITY_ASSET_AUDIT load_failed=%s"), *Asset.GetObjectPathString());
			bValid = false;
			continue;
		}
		bValid &= InspectReferences(*Object, NativeReferences, SoftReferences);
		TArray<FName> ReferencedPackages;
		Registry.GetDependencies(Asset.PackageName, ReferencedPackages, UE::AssetRegistry::EDependencyCategory::Package);
		Dependencies += ReferencedPackages.Num();
		for (FName Package : ReferencedPackages)
		{
			bValid &= !Package.ToString().Contains(TEXT("NexusUtilityWorldSubsystem"));
		}
		if (UBlueprint* Blueprint = Cast<UBlueprint>(Object))
		{
			++Blueprints;
			bValid &= Blueprint->ParentClass && !Blueprint->ParentClass->GetPathName().Contains(TEXT("NexusUtilityWorldSubsystem"));
			if (Blueprint->SimpleConstructionScript)
			{
				for (USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
				{
					if (Node && Node->ComponentTemplate)
					{
						++Templates;
						bValid &= InspectReferences(*Node->ComponentTemplate, NativeReferences, SoftReferences);
					}
				}
			}
			if (Blueprint->GeneratedClass)
			{
				if (UObject* Defaults = Blueprint->GeneratedClass->GetDefaultObject())
				{
					bValid &= InspectReferences(*Defaults, NativeReferences, SoftReferences);
				}
			}
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			bValid &= Blueprint->Status != BS_Error;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_ASSET_AUDIT roots=/Game,/NexusAI plugin_mounted=%d assets=%d packages=%d blueprints=%d component_templates=%d native_refs=%d soft_refs=%d package_dependencies=%d valid=%d"),
		bPluginMounted, Assets.Num(), Packages.Num(), Blueprints, Templates, NativeReferences, SoftReferences, Dependencies, bValid);
	return bValid;
}

bool WriteUtilitySmokeFixtures(const FString& Root)
{
	const FString ProfilePackage = Root + TEXT("/UtilitySmokeProfile");
	const FString MapPackage = Root + TEXT("/UtilitySmokeMap");
	const FString ProfileFilename = FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(ProfilePackage, FPackageName::GetAssetPackageExtension()));
	const FString MapFilename = FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(MapPackage, FPackageName::GetMapPackageExtension()));
	UNexusUtilityProfile* Profile = NewObject<UNexusUtilityProfile>(CreatePackage(*ProfilePackage),
		TEXT("UtilitySmokeProfile"), RF_Public | RF_Standalone);
	Profile->ProfileId = 717;
	Profile->FallbackOptionId = 99;
	Profile->Buckets.AddDefaulted_GetRef().Id = 1;
	FNexusUtilityOption& Option = Profile->Options.AddDefaulted_GetRef();
	Option.Id = 99;
	Option.BucketId = 1;
	Option.HfsmStateId = 99;
	if (Profile->RecookAuthoring() || !SaveOwned(*Profile, ProfileFilename))
	{
		return false;
	}
	UPackage* Package = CreatePackage(*MapPackage);
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("UtilitySmokeMap"), Package, true);
	if (!World)
	{
		return false;
	}
	World->SetFlags(RF_Public | RF_Standalone);
	AActor* Actor = World->SpawnActor<AActor>();
	if (!Actor)
	{
		World->DestroyWorld(false);
		return false;
	}
	UNexusUtilityAgentComponent* Component = NewObject<UNexusUtilityAgentComponent>(Actor, TEXT("UtilitySmokeAgent"),
		RF_Transactional);
	Component->Profile = Profile;
	Actor->AddInstanceComponent(Component);
	Component->RegisterComponent();
	const bool bSaved = SaveOwned(*World, MapFilename);
	const auto Revision = Profile->AcquireRevision();
	if (bSaved && Revision)
	{
		UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_SMOKE_FIXTURE map=%s profile=%s map_file=%s profile_file=%s option=99 revision=%llu"),
			*MapPackage, *ProfilePackage, *MapFilename, *ProfileFilename, Revision->GetCooked().GetRevision());
	}
	World->DestroyWorld(false);
	return bSaved && static_cast<bool>(Revision);
}
}

bool AuditUtilityAssets()
{
	TArray<FString> Mounted;
	FPackageName::QueryRootContentPaths(Mounted);
	TArray<FString> Roots{TEXT("/Game")};
	const bool bPluginMounted = Mounted.Contains(TEXT("/NexusAI/"));
	if (bPluginMounted)
	{
		Roots.Add(TEXT("/NexusAI"));
	}
	return AuditUtilityRoots(Roots, bPluginMounted);
}

bool WriteUtilityPackageSmokeFixtures()
{
	return WriteUtilitySmokeFixtures(TEXT("/Game/NexusAI_RuntimeSmoke_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
}

bool AuditUtilityAssetLifecycle()
{
	const FString Identity = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount = TEXT("/UtilityAuditLifecycle_") + Identity + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
		/ TEXT("Automation/UtilityAudit") / Identity) + TEXT("/");
	FPackageName::RegisterMountPoint(Mount, Directory);
	const FString Root = Mount + TEXT("Fixture");
	const FString MapObject = Root + TEXT("/UtilitySmokeMap.UtilitySmokeMap");
	bool bPassed = WriteUtilitySmokeFixtures(Root);
	CollectGarbage(RF_NoFlags);
	UWorld* Preserved = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (bPassed && Preserved)
	{
		const bool bWasInitialized = Preserved->IsInitialized();
		const int32 ExistingSubsystems = Preserved->GetSubsystemArrayCopy<UWorldSubsystem>().Num();
		bPassed = bWasInitialized && FindObject<UWorld>(nullptr, *MapObject) == nullptr
			&& AuditUtilityRoots({Root}, false);
		TWeakObjectPtr<UWorld> Audited = FindObject<UWorld>(nullptr, *MapObject);
		bPassed &= Audited.IsValid() && !Audited->IsInitialized()
			&& Audited->GetSubsystemArrayCopy<UWorldSubsystem>().Num() == 0;
		CollectGarbage(RF_NoFlags);
		bPassed &= !Audited.IsValid() && Preserved->IsInitialized() == bWasInitialized
			&& Preserved->GetSubsystemArrayCopy<UWorldSubsystem>().Num() == ExistingSubsystems;
	}
	else
	{
		bPassed = false;
	}
	if (Preserved)
	{
		Preserved->DestroyWorld(false);
	}
	FPackageName::UnRegisterMountPoint(Mount, Directory);
	return bPassed;
}
}
#endif
