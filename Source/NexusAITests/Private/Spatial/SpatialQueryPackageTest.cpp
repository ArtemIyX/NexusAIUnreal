#include "SpatialQueryAssetFixture.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Spatial/NexusSpatialQuery.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "Serialization/MemoryWriter.h"
#include "TimerManager.h"
#include "UObject/SavePackage.h"
#include <algorithm>

namespace Nexus::Spatial::Tests
{
class FSpatialQueryPackageFixture
{
public:
	~FSpatialQueryPackageFixture();
	[[nodiscard]] UNexusSpatialQuery* SaveAndReload(bool bMalform = false);
	[[nodiscard]] bool DidAttemptLoad() const { return bAttemptedLoad; }

private:
	static void Release(FString Mount, FString Content, FString Filename);
	[[nodiscard]] FString ChoosePackagePath(bool bMalform);
	[[nodiscard]] bool MalformCount(const FSpatialCookedQuery& Baseline) const;

	FString Mount;
	FString Content;
	FString Filename;
	bool bAttemptedLoad = false;
};

FSpatialQueryPackageFixture::~FSpatialQueryPackageFixture()
{
	if (Mount.IsEmpty())
	{
		return;
	}
	if (GEditor && GEditor->IsTimerManagerValid())
	{
		// Deferred asset validation still needs to resolve the temporary package.
		constexpr float ValidationGraceSeconds = 1.0F;
		FTimerHandle Timer;
		GEditor->GetTimerManager()->SetTimer(Timer, FTimerDelegate::CreateStatic(&FSpatialQueryPackageFixture::Release,
			MoveTemp(Mount), MoveTemp(Content), MoveTemp(Filename)), ValidationGraceSeconds, false);
		return;
	}
	Release(MoveTemp(Mount), MoveTemp(Content), MoveTemp(Filename));
}

void FSpatialQueryPackageFixture::Release(FString Mount, FString Content, FString Filename)
{
	FPackageName::UnRegisterMountPoint(Mount, Content);
	if (!Filename.IsEmpty())
	{
		IFileManager::Get().Delete(*Filename);
	}
}

FString FSpatialQueryPackageFixture::ChoosePackagePath(bool bMalform)
{
	if (!bMalform && FParse::Param(FCommandLine::Get(), TEXT("WriteNexusSpatialVerification")))
	{
		return TEXT("/Game/NexusSpatialVerification/FindCover");
	}
	const FString Session = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Mount = FString::Printf(TEXT("/NexusSpatialAutomation_%s/"), *Session);
	Content = FPaths::ProjectSavedDir() / TEXT("Automation/NexusSpatial") / Session + TEXT("/");
	FPackageName::RegisterMountPoint(Mount, Content);
	return Mount + TEXT("FindCover");
}

bool FSpatialQueryPackageFixture::MalformCount(const FSpatialCookedQuery& Baseline) const
{
	constexpr int64 MaxFixtureBytes = 1024 * 1024;
	const int64 FileSize = IFileManager::Get().FileSize(*Filename);
	TArray<uint8> File;
	if (FileSize <= 0 || FileSize > MaxFixtureBytes || !FFileHelper::LoadFileToArray(File, *Filename))
	{
		return false;
	}
	TArray<uint8> Needle;
	FMemoryWriter Writer(Needle, true);
	uint32 Version = 1;
	uint32 Count = FSpatialCookedQuery::PayloadSize;
	Writer << Version;
	Writer << Count;
	const std::span<const std::byte> Bytes = Baseline.GetBytes();
	Needle.Append(reinterpret_cast<const uint8*>(Bytes.data()), static_cast<int32>(Bytes.size()));
	uint8* const End = File.GetData() + File.Num();
	uint8* const Match = std::search(File.GetData(), End, Needle.GetData(), Needle.GetData() + Needle.Num());
	if (Match == End || std::search(Match + 1, End, Needle.GetData(), Needle.GetData() + Needle.Num()) != End)
	{
		return false;
	}
	static_assert(FSpatialCookedQuery::PayloadSize < 255);
	Match[sizeof(uint32)] = static_cast<uint8>(Count + 1);
	return FFileHelper::SaveArrayToFile(File, *Filename);
}

UNexusSpatialQuery* FSpatialQueryPackageFixture::SaveAndReload(bool bMalform)
{
	const FString PackagePath = ChoosePackagePath(bMalform);
	const FString Target = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
	if (IFileManager::Get().FileExists(*Target) || !IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target), true))
	{
		return nullptr;
	}
	Filename = Target;
	UPackage* Package = CreatePackage(*PackagePath);
	if (!IsValid(Package))
	{
		return nullptr;
	}
	UNexusSpatialQuery* Asset = NewObject<UNexusSpatialQuery>(Package, TEXT("FindCover"), RF_Public | RF_Standalone);
	if (!IsValid(Asset))
	{
		return nullptr;
	}
	FSpatialQueryAssetFixture::Author(*Asset);
	FSavePackageArgs SaveOptions;
	SaveOptions.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Asset, *Filename, SaveOptions))
	{
		return nullptr;
	}
	const FSpatialCookedQueryLease Baseline = Asset->AcquireRevision();
	const TWeakObjectPtr<UNexusSpatialQuery> Previous(Asset);
	Asset = nullptr;
	if (!UPackageTools::UnloadPackages(TArray<UPackage*>{Package}) || Previous.IsValid())
	{
		return nullptr;
	}
	if (bMalform && (!Baseline || !MalformCount(*Baseline)))
	{
		return nullptr;
	}
	bAttemptedLoad = true;
	return LoadObject<UNexusSpatialQuery>(nullptr, *(PackagePath + TEXT(".FindCover")), nullptr, bMalform ? LOAD_NoWarn : LOAD_None);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialQueryPackageTest, "NexusAI.Spatial.Authoring.Package",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialQueryPackageTest::RunTest(const FString&)
{
	FSpatialQueryPackageFixture Fixture;
	const UNexusSpatialQuery* Asset = Fixture.SaveAndReload();
	const FSpatialCookedQueryLease Lease = Asset ? Asset->AcquireRevision() : FSpatialCookedQueryLease{};
	if (!TestTrue(TEXT("A saved package loads its exact cooked query after unloading the original object"),
		Asset && Lease && Lease->GetRevision() == FSpatialQueryAssetFixture::ExpectedRevision
			&& Lease->GetBytes().size() == FSpatialCookedQuery::PayloadSize))
	{
		return false;
	}
	FString Hex;
	Hex.Reserve(static_cast<int32>(Lease->GetBytes().size() * 2));
	for (std::byte Byte : Lease->GetBytes())
	{
		Hex.Appendf(TEXT("%02x"), std::to_integer<unsigned int>(Byte));
	}
	AddInfo(FString::Printf(TEXT("NEXUS_SPATIAL_QUERY_ASSET path=%s revision=%llu payload=%s"),
		*Asset->GetPathName(), static_cast<uint64>(Lease->GetRevision()), *Hex));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSpatialMalformedQueryPackageTest, "NexusAI.Spatial.Authoring.MalformedPackage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSpatialMalformedQueryPackageTest::RunTest(const FString&)
{
	FSpatialQueryPackageFixture Fixture;
	const UNexusSpatialQuery* Asset = Fixture.SaveAndReload(true);
	return TestTrue(TEXT("A malformed native export count fails to publish during a real package load"),
		Fixture.DidAttemptLoad() && (!Asset || !Asset->AcquireRevision()));
}
}
#endif
