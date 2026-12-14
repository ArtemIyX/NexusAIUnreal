#include "SpatialAssetIntegration.h"

#if WITH_EDITOR
#include "SpatialNativeWorld.h"
#include "Utility/UtilityAssetIntegration.h"
#include "Spatial/SpatialQueryDefinitionCodec.h"
#include "Runtime/NexusAIWorldSubsystem.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/ActorComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavigationSystem.h"
#include "ObjectTools.h"
#include "Subsystems/WorldSubsystem.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"
#include "UObject/StrongObjectPtr.h"
#include "Templates/UniquePtr.h"

namespace Nexus::Spatial::Tests
{
namespace
{
struct FSpatialAssetAuditCounts
{
	int32 Native = 0;
	int32 Soft = 0;
	int32 Components = 0;
};
bool SpatialReferenceAllowed(const FString& Path)
{
	return !Path.Contains(TEXT("NexusSpatialWorldSubsystem"));
}
bool SpatialClassAllowed(const UClass* Class)
{
	for (const UClass* Current = Class; Current; Current = Current->GetSuperClass())
	{
		if (!SpatialReferenceAllowed(Current->GetPathName())) { return false; }
	}
	return true;
}
bool InspectSpatialProperty(const FProperty& Property, const void* Value, FSpatialAssetAuditCounts& Counts)
{
	bool bValid = true;
	if (const auto* Class = CastField<FClassProperty>(&Property))
	{
		bValid &= SpatialClassAllowed(Class->MetaClass);
	}
	else if (const auto* SoftClass = CastField<FSoftClassProperty>(&Property))
	{
		bValid &= SpatialClassAllowed(SoftClass->MetaClass);
	}
	if (const auto* Soft = CastField<FSoftObjectProperty>(&Property))
	{
		const FString Path = Soft->GetPropertyValue(Value).ToSoftObjectPath().ToString();
		Counts.Soft += Path.IsEmpty() ? 0 : 1;
		return bValid && SpatialReferenceAllowed(Path) && SpatialClassAllowed(Soft->PropertyClass);
	}
	if (const auto* Object = CastField<FObjectPropertyBase>(&Property))
	{
		bValid &= SpatialClassAllowed(Object->PropertyClass);
		if (const UObject* Referenced = Object->GetObjectPropertyValue(Value))
		{
			++Counts.Native;
			return bValid && SpatialReferenceAllowed(Referenced->GetPathName()) && SpatialClassAllowed(Referenced->GetClass());
		}
	}
	else if (const auto* Struct = CastField<FStructProperty>(&Property))
	{
		for (TFieldIterator<FProperty> Field(Struct->Struct); Field; ++Field)
		{
			for (int32 Index = 0; Index < Field->ArrayDim; ++Index)
			{
				bValid &= InspectSpatialProperty(**Field, Field->ContainerPtrToValuePtr<void>(Value, Index), Counts);
			}
		}
	}
	else if (const auto* Array = CastField<FArrayProperty>(&Property))
	{
		FScriptArrayHelper Values(Array, Value);
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			bValid &= InspectSpatialProperty(*Array->Inner, Values.GetRawPtr(Index), Counts);
		}
	}
	else if (const auto* Set = CastField<FSetProperty>(&Property))
	{
		FScriptSetHelper Values(Set, Value);
		for (int32 Index = 0; Index < Values.GetMaxIndex(); ++Index)
		{
			if (Values.IsValidIndex(Index)) { bValid &= InspectSpatialProperty(*Set->ElementProp, Values.GetElementPtr(Index), Counts); }
		}
	}
	else if (const auto* Map = CastField<FMapProperty>(&Property))
	{
		FScriptMapHelper Values(Map, Value);
		for (int32 Index = 0; Index < Values.GetMaxIndex(); ++Index)
		{
			if (Values.IsValidIndex(Index))
			{
				bValid &= InspectSpatialProperty(*Map->KeyProp, Values.GetKeyPtr(Index), Counts);
				bValid &= InspectSpatialProperty(*Map->ValueProp, Values.GetValuePtr(Index), Counts);
			}
		}
	}
	return bValid;
}
bool InspectSpatialObject(UObject& Object, FSpatialAssetAuditCounts& Counts)
{
	bool bValid = SpatialClassAllowed(Object.GetClass());
	if (Object.IsA<UActorComponent>()) { ++Counts.Components; }
	for (TFieldIterator<FProperty> Field(Object.GetClass()); Field; ++Field)
	{
		for (int32 Index = 0; Index < Field->ArrayDim; ++Index)
		{
			bValid &= InspectSpatialProperty(**Field, Field->ContainerPtrToValuePtr<void>(&Object, Index), Counts);
		}
	}
	return bValid;
}
bool AuditSpatialRoots(const TArray<FString>& Roots, bool bPluginMounted)
{
	Utility::Tests::FUtilityAssetWorldScope LoadedWorlds;
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous(Roots, true);
	FARFilter Filter;
	Filter.bRecursivePaths = true;
	for (const FString& Root : Roots) { Filter.PackagePaths.Add(FName(Root)); }
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	TSet<FName> Packages;
	FSpatialAssetAuditCounts Counts;
	int32 Blueprints = 0;
	int32 Dependencies = 0;
	bool bValid = true;
	for (const auto& Asset : Assets)
	{
		Packages.Add(Asset.PackageName);
		UObject* Object = Asset.GetAsset();
		if (!Object)
		{
			UE_LOG(LogTemp, Error, TEXT("NEXUS_SPATIAL_ASSET_AUDIT load_failed=%s"), *Asset.GetObjectPathString());
			bValid = false;
			continue;
		}
		TArray<FName> Referenced;
		Registry.GetDependencies(Asset.PackageName, Referenced, UE::AssetRegistry::EDependencyCategory::Package);
		Dependencies += Referenced.Num();
		for (FName Name : Referenced) { bValid &= SpatialReferenceAllowed(Name.ToString()); }
		if (auto* Blueprint = Cast<UBlueprint>(Object))
		{
			++Blueprints;
			bValid &= Blueprint->ParentClass && SpatialClassAllowed(Blueprint->ParentClass);
			FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
			bValid &= Blueprint->Status != BS_Error;
			if (Blueprint->GeneratedClass)
			{
				bValid &= InspectSpatialObject(*Blueprint->GeneratedClass->GetDefaultObject(), Counts);
			}
		}
		for (TObjectIterator<UObject> Iterator; Iterator; ++Iterator)
		{
			if (Iterator->GetOutermost() == Object->GetOutermost()) { bValid &= InspectSpatialObject(**Iterator, Counts); }
		}
	}
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_ASSET_AUDIT plugin_mounted=%d assets=%d packages=%d blueprints=%d component_templates=%d native_refs=%d soft_refs=%d package_dependencies=%d valid=%d"),
		bPluginMounted, Assets.Num(), Packages.Num(), Blueprints, Counts.Components, Counts.Native, Counts.Soft, Dependencies, bValid);
	return bValid;
}
bool WriteSpatialSmokeMap(const FString& Root)
{
#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
	const FString MapPackage = Root + TEXT("/SpatialSmokeMap");
	const FString Filename = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(MapPackage, FPackageName::GetMapPackageExtension()));
	if (IFileManager::Get().FileExists(*Filename) || !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true)) { return false; }
	UPackage* Package = CreatePackage(*MapPackage);
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, TEXT("SpatialSmokeMap"), Package, true);
	if (!World) { return false; }
	World->SetFlags(RF_Public | RF_Standalone);
	GEngine->CreateNewWorldContext(EWorldType::Editor).SetCurrentWorld(World);
	bool bSaved = false;
	if (FSpatialNativeWorld::BuildPackageGeometry(*World))
	{
		auto* Navigation = UNavigationSystemV1::GetCurrent(World);
		auto* Mesh = Navigation ? Cast<ARecastNavMesh>(Navigation->GetDefaultNavDataInstance(FNavigationSystem::DontCreate)) : nullptr;
		if (Mesh)
		{
			Mesh->EnsureBuildCompletion();
			int32 TileX = 0;
			int32 TileY = 0;
			TArray<FNavTileRef> Tiles;
			if (Mesh->GetNavMeshTileXY(FVector(-120.0, 110.0, 30.0), TileX, TileY))
			{
				Mesh->GetNavMeshTilesAt(TileX, TileY, Tiles);
			}
			std::uint64_t Tile = 0;
			for (FNavTileRef Candidate : Tiles)
			{
				if (Candidate.IsValid()) { Tile = static_cast<std::uint64_t>(Candidate); break; }
			}
			if (Tile != 0 && Package->GetExternalPackages().Num() == 0)
			{
				FSavePackageArgs Arguments;
				Arguments.TopLevelFlags = RF_Public | RF_Standalone;
				bSaved = UPackage::SavePackage(Package, World, *Filename, Arguments);
				TArray<FString> CreatedFiles;
				IFileManager::Get().FindFilesRecursive(CreatedFiles, *FPaths::GetPath(Filename), TEXT("*"), true, false);
				bSaved &= CreatedFiles.Num() == 1 && CreatedFiles.Contains(Filename);
				FSpatialQueryDefinition Definition;
				Definition.Id = 1901;
				Definition.ResultLimit = 1;
				FSpatialQueryDefinitionValue Cooked;
				bSaved &= FSpatialQueryDefinitionCodec::Cook(Definition, Cooked) == ESpatialStatus::Ready;
				if (bSaved)
				{
					UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_SMOKE_FIXTURE root=%s map=%s map_file=%s packages=1 baked_tile=%llu definition=1901 definition_revision=%llu"),
						*Root, *MapPackage, *Filename, static_cast<std::uint64_t>(Tile), Cooked.Revision);
				}
			}
		}
	}
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return bSaved;
#else
	return false;
#endif
}
}

bool AuditSpatialAssets()
{
	TArray<FString> Mounted;
	FPackageName::QueryRootContentPaths(Mounted);
	TArray<FString> Roots{TEXT("/Game")};
	const bool bPluginMounted = Mounted.Contains(TEXT("/NexusAI/"));
	if (bPluginMounted) { Roots.Add(TEXT("/NexusAI")); }
	return AuditSpatialRoots(Roots, bPluginMounted);
}
bool WriteSpatialPackageSmokeFixtures()
{
	return WriteSpatialSmokeMap(TEXT("/Game/NexusAI_SpatialSmoke_") + FGuid::NewGuid().ToString(EGuidFormats::Digits));
}
bool RemoveSpatialPackageSmokeFixtures(const FString& Root)
{
	const FString Prefix = TEXT("/Game/NexusAI_SpatialSmoke_");
	FGuid Identity;
	if (!Root.StartsWith(Prefix, ESearchCase::CaseSensitive) || Root.Len() != Prefix.Len() + 32
		|| !FGuid::ParseExact(Root.Mid(Prefix.Len()), EGuidFormats::Digits, Identity) || !Identity.IsValid()) { return false; }
	const FString Directory = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Root));
	if (!FPaths::IsUnderDirectory(Directory, FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()))) { return false; }
	const FName PackageName(*(Root + TEXT("/SpatialSmokeMap")));
	const FString Filename = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(PackageName.ToString(), FPackageName::GetMapPackageExtension()));
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Directory, TEXT("*"), true, false);
	if (Files.Num() != 1 || Files[0] != Filename) { return false; }
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({Root}, true);
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(Root));
	Filter.bRecursivePaths = true;
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	if (Assets.Num() != 1 || Assets[0].PackageName != PackageName) { return false; }
	TArray<FName> Referencers;
	Registry.GetReferencers(PackageName, Referencers, UE::AssetRegistry::EDependencyCategory::Package);
	for (FName Reference : Referencers)
	{
		if (Reference != PackageName) { return false; }
	}
	Utility::Tests::FUtilityAssetWorldScope LoadedWorlds;
	UWorld* World = Cast<UWorld>(Assets[0].GetAsset());
	if (!World || LoadedWorlds.WasPresent(*World) || World->HasBegunPlay() || World->IsGameWorld()
		|| (GEngine && GEngine->GetWorldContextFromWorld(World)) || World->GetOutermost()->GetExternalPackages().Num() != 0) { return false; }
	UPackage* Package = World->GetOutermost();
	LoadedWorlds.Cleanup();
	if (!ObjectTools::DeleteSingleObject(World, false)) { return false; }
	TArray<UPackage*> Packages{Package};
	ObjectTools::CleanupAfterSuccessfulDelete(Packages, false);
	Registry.ScanPathsSynchronous({Root}, true);
	Assets.Reset();
	Registry.GetAssets(Filter, Assets);
	const bool bRemoved = Assets.IsEmpty() && !IFileManager::Get().FileExists(*Filename);
	UE_LOG(LogTemp, Display, TEXT("NEXUS_SPATIAL_SMOKE_CLEANUP root=%s deleted=%d remaining_root_assets=%d complete=%d"),
		*Root, bRemoved ? 1 : 0, Assets.Num(), bRemoved);
	return AuditSpatialAssets() && bRemoved;
}
bool AuditSpatialClassConstraints()
{
	TStrongObjectPtr<UClass> Owner(NewObject<UClass>(GetTransientPackage()));
	TStrongObjectPtr<UClass> Legacy(NewObject<UClass>(GetTransientPackage(),
		FName(*(TEXT("NexusSpatialWorldSubsystemAuditConstraint_") + FGuid::NewGuid().ToString(EGuidFormats::Digits)))));
	Owner->SetSuperStruct(UObject::StaticClass());
	Legacy->SetSuperStruct(UObject::StaticClass());
	Owner->ClassFlags |= CLASS_Abstract | CLASS_Transient;
	Legacy->ClassFlags |= CLASS_Abstract | CLASS_Transient;
	TUniquePtr<FClassProperty> HardClass(static_cast<FClassProperty*>(
		FClassProperty::Construct(FFieldVariant(Owner.Get()), TEXT("EmptyHardClass"), RF_Transient)));
	TUniquePtr<FSoftClassProperty> SoftClass(static_cast<FSoftClassProperty*>(
		FSoftClassProperty::Construct(FFieldVariant(Owner.Get()), TEXT("EmptySoftClass"), RF_Transient)));
	HardClass->SetPropertyClass(UClass::StaticClass());
	SoftClass->SetPropertyClass(UClass::StaticClass());
	HardClass->SetPropertyFlags(CPF_TObjectPtr | CPF_UObjectWrapper);
	SoftClass->SetPropertyFlags(CPF_UObjectWrapper);
	HardClass->SetMetaClass(Legacy.Get());
	SoftClass->SetMetaClass(Legacy.Get());
	TObjectPtr<UObject> EmptyHard{nullptr};
	FSoftObjectPtr EmptySoft{FSoftObjectPath{}};
	FSpatialAssetAuditCounts Counts;
	const bool bRejectsEmptyLegacy = !InspectSpatialProperty(*HardClass, &EmptyHard, Counts)
		&& !InspectSpatialProperty(*SoftClass, &EmptySoft, Counts);
	HardClass->SetMetaClass(UNexusAIWorldSubsystem::StaticClass());
	SoftClass->SetMetaClass(UNexusAIWorldSubsystem::StaticClass());
	const bool bAllowsEmptyCurrent = InspectSpatialProperty(*HardClass, &EmptyHard, Counts)
		&& InspectSpatialProperty(*SoftClass, &EmptySoft, Counts);
	const bool bConstraintsValid = bRejectsEmptyLegacy && bAllowsEmptyCurrent && EmptyHard.Get() == nullptr && EmptySoft.IsNull()
		&& HardClass->GetClass() == FClassProperty::StaticClass() && SoftClass->GetClass() == FSoftClassProperty::StaticClass()
		&& HardClass->GetElementSize() == sizeof(EmptyHard) && SoftClass->GetElementSize() == sizeof(EmptySoft)
		&& Counts.Native == 0 && Counts.Soft == 0;
	TWeakObjectPtr<UClass> RetiredOwner = Owner.Get();
	TWeakObjectPtr<UClass> RetiredLegacy = Legacy.Get();
	HardClass.Reset();
	SoftClass.Reset();
	Owner.Reset();
	Legacy.Reset();
	CollectGarbage(RF_NoFlags);
	const UWorld::InitializationValues Values = UWorld::InitializationValues().CreateNavigation(false).CreateAISystem(false)
		.AllowAudioPlayback(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* Probe = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	const bool bWorldReady = Probe && Probe->IsInitialized() && Probe->GetSubsystem<UNexusAIWorldSubsystem>() != nullptr;
	if (Probe) { Probe->DestroyWorld(false); }
	return bConstraintsValid && !RetiredOwner.IsValid() && !RetiredLegacy.IsValid() && bWorldReady;
}

bool AuditSpatialAssetLifecycle()
{
#if WITH_DEV_AUTOMATION_TESTS && WITH_RECAST
	const FString Identity = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount = TEXT("/SpatialAuditLifecycle_") + Identity + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/SpatialAudit") / Identity) + TEXT("/");
	FPackageName::RegisterMountPoint(Mount, Directory);
	const FString Root = Mount + TEXT("Fixture");
	const FString ObjectPath = Root + TEXT("/SpatialSmokeMap.SpatialSmokeMap");
	bool bPassed = WriteSpatialSmokeMap(Root);
	CollectGarbage(RF_NoFlags);
	UWorld* Preserved = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (bPassed && Preserved)
	{
		const bool bInitialized = Preserved->IsInitialized();
		const int32 Subsystems = Preserved->GetSubsystemArrayCopy<UWorldSubsystem>().Num();
		bPassed = bInitialized && FindObject<UWorld>(nullptr, *ObjectPath) == nullptr && AuditSpatialRoots({Root}, false);
		TWeakObjectPtr<UWorld> Audited = FindObject<UWorld>(nullptr, *ObjectPath);
		bPassed &= Audited.IsValid() && !Audited->IsInitialized() && Audited->GetSubsystemArrayCopy<UWorldSubsystem>().Num() == 0;
		CollectGarbage(RF_NoFlags);
		bPassed &= !Audited.IsValid() && Preserved->IsInitialized() == bInitialized
			&& Preserved->GetSubsystemArrayCopy<UWorldSubsystem>().Num() == Subsystems;
	}
	else { bPassed = false; }
	if (Preserved) { Preserved->DestroyWorld(false); }
	FPackageName::UnRegisterMountPoint(Mount, Directory);
	return bPassed;
#else
	return true;
#endif
}
}
#endif
