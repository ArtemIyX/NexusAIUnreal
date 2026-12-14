#include "NexusUtilityFixtureTestAssetsCommandlet.h"

#if WITH_EDITOR
#include "UtilityFixtureVerification.h"

#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace Nexus::Utility::Tests
{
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
	using FBuilder = Nexus::Utility::Tests::FUtilityCliAssetBuilder;
	if (FParse::Param(*Params, TEXT("WriteFixtureVerificationAssets")) && FBuilder::Prepare() && FBuilder::Save())
	{
		return 0;
	}
#endif
	return 2;
}
