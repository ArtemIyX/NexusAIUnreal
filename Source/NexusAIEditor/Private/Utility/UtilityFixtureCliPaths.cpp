#include "UtilityFixtureCliPaths.h"

#include "Utility/NexusUtilityFixtureSet.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Modules/ModuleManager.h"

namespace Nexus::Utility
{
class FUtilityFixturePathCollector
{
public:
	static constexpr int32 MaxSets = 64;
	static constexpr int32 MaxPathChars = 512;

	explicit FUtilityFixturePathCollector(TArray<FString>& Paths) : Paths(Paths) {}
	[[nodiscard]] bool operator()(const FAssetData& Data);

	bool bExceeded = false;

private:
	TArray<FString>& Paths;
};

class FUtilityFixturePathOrder
{
public:
	[[nodiscard]] bool operator()(const FString& First, const FString& Second) const
	{
		return First.Compare(Second, ESearchCase::CaseSensitive) < 0;
	}
};

bool FUtilityFixturePathCollector::operator()(const FAssetData& Data)
{
	if (Paths.Num() >= MaxSets)
	{
		bExceeded = true;
		return false;
	}
	FString Path = Data.GetSoftObjectPath().ToString();
	if (Path.Len() > MaxPathChars)
	{
		bExceeded = true;
		return false;
	}
	Paths.Add(MoveTemp(Path));
	return true;
}

bool FUtilityFixtureCliPaths::Read(const FString& Params, TArray<FString>& Out)
{
	FString Requested;
	const bool bExplicit = FParse::Value(*Params, TEXT("Sets="), Requested, false);
	const bool bAll = FParse::Param(*Params, TEXT("All"));
	if (bExplicit == bAll || !(bAll ? Discover(Out) : Parse(Requested, Out)) || Out.IsEmpty())
	{
		return false;
	}
	Out.Sort(FUtilityFixturePathOrder{});
	TSet<FSoftObjectPath> Unique;
	Unique.Reserve(Out.Num());
	for (const FString& Path : Out)
	{
		const FSoftObjectPath Identity(Path);
		if (Unique.Contains(Identity))
		{
			return false;
		}
		Unique.Add(Identity);
	}
	return true;
}

bool FUtilityFixtureCliPaths::Discover(TArray<FString>& Out)
{
	FAssetRegistryModule* Module = FModuleManager::LoadModulePtr<FAssetRegistryModule>(TEXT("AssetRegistry"));
	if (!Module)
	{
		return false;
	}
	IAssetRegistry& Registry = Module->Get();
	Registry.SearchAllAssets(true);
	FARFilter Filter;
	Filter.ClassPaths.Add(UNexusUtilityFixtureSet::StaticClass()->GetClassPathName());
	Filter.bRecursiveClasses = true;
	Filter.bIncludeOnlyOnDiskAssets = true;

	FUtilityFixturePathCollector Collector(Out);
	return Registry.EnumerateAssets(Filter, Collector) && !Collector.bExceeded;
}

bool FUtilityFixtureCliPaths::Parse(FStringView Requested, TArray<FString>& Out)
{
	using FLimits = FUtilityFixturePathCollector;
	while (!Requested.IsEmpty())
	{
		int32 Separator = INDEX_NONE;
		const bool bHasMore = Requested.FindChar(TEXT(','), Separator);
		const FStringView Path = bHasMore ? Requested.Left(Separator) : Requested;
		if (Out.Num() >= FLimits::MaxSets || Path.Len() > FLimits::MaxPathChars || !FPackageName::IsValidObjectPath(Path))
		{
			return false;
		}
		Out.Add(FString(Path));
		if (!bHasMore)
		{
			return true;
		}
		Requested.RightChopInline(Separator + 1);
	}
	return false;
}
}
