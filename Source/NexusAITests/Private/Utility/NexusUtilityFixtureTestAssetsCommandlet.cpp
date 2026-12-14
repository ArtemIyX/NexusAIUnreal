#include "NexusUtilityFixtureTestAssetsCommandlet.h"

#if WITH_EDITOR
#include "UtilityFixtureVerification.h"
#include "UtilityAssetIntegration.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/World.h"
#include "Misc/Guid.h"
#include "Modules/ModuleManager.h"
#include "ObjectTools.h"

#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace Nexus::Utility::Tests
{
namespace
{
bool RemoveUtilityPackageSmoke(const FString& Root)
{
	const FString Prefix = TEXT("/Game/NexusAI_RuntimeSmoke_");
	FGuid Identity;
	if (!Root.StartsWith(Prefix, ESearchCase::CaseSensitive) || Root.Len() != Prefix.Len() + 32
		|| !FGuid::ParseExact(Root.Mid(Prefix.Len()), EGuidFormats::Digits, Identity) || !Identity.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses an invalid generated root: %s"), *Root);
		return false;
	}
	const FString Directory = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(Root));
	const FString Content = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
	if (!FPaths::IsUnderDirectory(Directory, Content))
	{
		UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses a root outside project Content"));
		return false;
	}
	const FName MapPackage(*(Root + TEXT("/UtilitySmokeMap")));
	const FName ProfilePackage(*(Root + TEXT("/UtilitySmokeProfile")));
	const FString MapFilename = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(
		MapPackage.ToString(), FPackageName::GetMapPackageExtension()));
	const FString ProfileFilename = FPaths::ConvertRelativePathToFull(FPackageName::LongPackageNameToFilename(
		ProfilePackage.ToString(), FPackageName::GetAssetPackageExtension()));
	TArray<FString> Files;
	IFileManager::Get().FindFilesRecursive(Files, *Directory, TEXT("*"), true, false);
	if (Files.Num() != 2 || !Files.Contains(MapFilename) || !Files.Contains(ProfileFilename))
	{
		UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup requires exactly the generated map/profile files in %s"), *Directory);
		return false;
	}
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.ScanPathsSynchronous({Root}, true);
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(Root));
	Filter.bRecursivePaths = true;
	TArray<FAssetData> Assets;
	Registry.GetAssets(Filter, Assets);
	if (Assets.Num() != 2)
	{
		UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses unexpected asset count %d"), Assets.Num());
		return false;
	}
	FUtilityAssetWorldScope LoadedWorlds;
	TArray<UObject*> Objects;
	TArray<UPackage*> Packages;
	for (FName Name : {MapPackage, ProfilePackage})
	{
		const FAssetData* Asset = Assets.FindByPredicate([Name](const FAssetData& Item) { return Item.PackageName == Name; });
		if (!Asset)
		{
			return false;
		}
		TArray<FName> Referencers;
		Registry.GetReferencers(Name, Referencers, UE::AssetRegistry::EDependencyCategory::Package);
		for (FName Referencer : Referencers)
		{
			if (Referencer != MapPackage && Referencer != ProfilePackage)
			{
				UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses external referencer %s"), *Referencer.ToString());
				return false;
			}
		}
		UObject* Object = Asset->GetAsset();
		if (!Object || Object->GetOutermost()->GetFName() != Name
			|| (Name == MapPackage && !Object->IsA<UWorld>())
			|| (Name == ProfilePackage && !Object->IsA<UNexusUtilityProfile>())
			|| Object->GetOutermost()->GetExternalPackages().Num() != 0)
		{
			UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses unexpected object or external packages"));
			return false;
		}
		if (UWorld* World = Cast<UWorld>(Object))
		{
			if (LoadedWorlds.WasPresent(*World) || World->HasBegunPlay() || World->IsGameWorld())
			{
				UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses an already loaded world"));
				return false;
			}
		}
		if (UNexusUtilityProfile* Profile = Cast<UNexusUtilityProfile>(Object))
		{
			const auto Revision = Profile->AcquireRevision();
			if (!Revision || Revision->GetCooked().GetSettings().Id != 717
				|| Revision->GetCooked().GetSettings().FallbackOptionId != 99
				|| Revision->GetCooked().GetOptions().size() != 1
				|| Revision->GetCooked().GetOptions()[0].Id != 99
				|| Revision->GetCooked().GetOptions()[0].HfsmStateId != 99)
			{
				UE_LOG(LogTemp, Error, TEXT("Utility smoke cleanup refuses an unexpected profile identity"));
				return false;
			}
		}
		Objects.Add(Object);
		Packages.Add(Object->GetOutermost());
	}
	// Delete only these two validated objects; bulk deletion can expand its input through editor delegates.
	for (UObject* Object : Objects)
	{
		if (!ObjectTools::DeleteSingleObject(Object, false))
		{
			return false;
		}
	}
	ObjectTools::CleanupAfterSuccessfulDelete(Packages, false);
	Registry.ScanPathsSynchronous({Root}, true);
	TArray<FAssetData> Remaining;
	Registry.GetAssets(Filter, Remaining);
	const bool bRemoved = Remaining.IsEmpty() && !IFileManager::Get().FileExists(*MapFilename)
		&& !IFileManager::Get().FileExists(*ProfileFilename);
	UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_SMOKE_CLEANUP root=%s deleted=%d remaining_root_assets=%d complete=%d"),
		*Root, bRemoved ? 2 : 0, Remaining.Num(), bRemoved);
	return AuditUtilityAssets() && bRemoved;
}
}

class FUtilityCliAssetBuilder
{
public:
	[[nodiscard]] static bool Prepare();
	[[nodiscard]] static bool Save();

private:
	static FString PackageName(const TCHAR* Name);
	static FString Filename(const TCHAR* Name);
	[[nodiscard]] static UNexusUtilityFixtureSet* NewSet(const TCHAR* Name, int32 Id, UNexusUtilityProfile* Profile);
	[[nodiscard]] static bool Write(UObject& Asset, const TCHAR* Name);

	static constexpr const TCHAR* Root = TEXT("/Game/NexusUtilityFixtureVerification/");
	static constexpr const TCHAR* ProfileName = TEXT("FixtureProfile");
	static constexpr const TCHAR* Passing = TEXT("PassingFixtures");
	static constexpr const TCHAR* Failing = TEXT("FailingFixtures");
	static constexpr const TCHAR* Invalid = TEXT("InvalidFixtures");
};

bool FUtilityCliAssetBuilder::Prepare()
{
	const TCHAR* Names[]{ProfileName, Passing, Failing, Invalid};
	for (const TCHAR* Name : Names)
	{
		if (IFileManager::Get().FileExists(*Filename(Name)))
		{
			UE_LOG(LogTemp, Display, TEXT("Fixture verification refuses to overwrite %s"), *Filename(Name));
			return false;
		}
	}
	return IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename(ProfileName)), true);
}

bool FUtilityCliAssetBuilder::Save()
{
	UPackage* Package = CreatePackage(*PackageName(ProfileName));
	UNexusUtilityProfile* Profile = NewObject<UNexusUtilityProfile>(Package, FName(ProfileName), RF_Public | RF_Standalone);
	FUtilityFixtureVerification::AuthorProfile(*Profile);
	if (Profile->RecookAuthoring() || !Write(*Profile, ProfileName))
	{
		return false;
	}
	UNexusUtilityFixtureSet* Good = NewSet(Passing, 701, Profile);
	Good->Fixtures.Add(FUtilityFixtureVerification::Passing(20));
	Good->Fixtures.Add(FUtilityFixtureVerification::Passing(10));

	UNexusUtilityFixtureSet* Bad = NewSet(Failing, 702, Profile);
	FNexusUtilityDecisionFixture& Mismatch = Bad->Fixtures.AddDefaulted_GetRef();
	Mismatch.Id = 10;
	Mismatch.ExpectedWinner.OptionId = FUtilityFixtureVerification::Inspect;

	UNexusUtilityFixtureSet* Malformed = NewSet(Invalid, 703, Profile);
	Malformed->Fixtures.Add(FUtilityFixtureVerification::Passing(10));
	Malformed->Fixtures[0].Facts.Add({FUtilityFixtureVerification::Health, ENexusUtilityFactType::Int32,
		ENexusUtilityFactSource::OwnBody, 1.0});
	return Write(*Good, Passing) && Write(*Bad, Failing) && Write(*Malformed, Invalid);
}

FString FUtilityCliAssetBuilder::PackageName(const TCHAR* Name)
{
	return FString(Root) + Name;
}

FString FUtilityCliAssetBuilder::Filename(const TCHAR* Name)
{
	return FPaths::ConvertRelativePathToFull(
		FPackageName::LongPackageNameToFilename(PackageName(Name), FPackageName::GetAssetPackageExtension()));
}

UNexusUtilityFixtureSet* FUtilityCliAssetBuilder::NewSet(const TCHAR* Name, int32 Id, UNexusUtilityProfile* Profile)
{
	UPackage* Package = CreatePackage(*PackageName(Name));
	UNexusUtilityFixtureSet* Set = NewObject<UNexusUtilityFixtureSet>(Package, FName(Name), RF_Public | RF_Standalone);
	Set->SetId = Id;
	Set->Profile = Profile;
	return Set;
}

bool FUtilityCliAssetBuilder::Write(UObject& Asset, const TCHAR* Name)
{
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	const bool bSaved = UPackage::SavePackage(Asset.GetOutermost(), &Asset, *Filename(Name), Args);
	if (bSaved)
	{
		UE_LOG(LogTemp, Display, TEXT("NEXUS_UTILITY_TEST_ASSET %s.%s"), *PackageName(Name), Name);
	}
	return bSaved;
}
}
#endif

UNexusUtilityFixtureTestAssetsCommandlet::UNexusUtilityFixtureTestAssetsCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
	ShowErrorCount = false;
}

int32 UNexusUtilityFixtureTestAssetsCommandlet::Main(const FString& Params)
{
#if WITH_EDITOR
	FString CleanupRoot;
	if (FParse::Value(*Params, TEXT("RemoveUtilityPackageSmoke="), CleanupRoot))
	{
		return Nexus::Utility::Tests::RemoveUtilityPackageSmoke(CleanupRoot) ? 0 : 1;
	}
	if (FParse::Param(*Params, TEXT("AuditUtilityAssets")))
	{
		return Nexus::Utility::Tests::AuditUtilityAssets() ? 0 : 1;
	}
	if (FParse::Param(*Params, TEXT("WriteUtilityPackageSmoke")))
	{
		return Nexus::Utility::Tests::WriteUtilityPackageSmokeFixtures() ? 0 : 1;
	}
	using FBuilder = Nexus::Utility::Tests::FUtilityCliAssetBuilder;
	if (FParse::Param(*Params, TEXT("WriteFixtureVerificationAssets")) && FBuilder::Prepare() && FBuilder::Save())
	{
		return 0;
	}
#endif
	return 2;
}
