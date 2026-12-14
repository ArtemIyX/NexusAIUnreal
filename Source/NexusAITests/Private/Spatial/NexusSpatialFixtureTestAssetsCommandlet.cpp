#include "NexusSpatialFixtureTestAssetsCommandlet.h"

#if WITH_EDITOR
#include "SpatialAssetIntegration.h"
#include "Misc/Parse.h"
#endif

UNexusSpatialFixtureTestAssetsCommandlet::UNexusSpatialFixtureTestAssetsCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
	ShowErrorCount = false;
}

int32 UNexusSpatialFixtureTestAssetsCommandlet::Main(const FString& Params)
{
#if WITH_EDITOR
	using namespace Nexus::Spatial::Tests;
	FString Root;
	if (FParse::Value(*Params, TEXT("RemoveSpatialPackageSmoke="), Root))
	{
		const bool bRemoved = RemoveSpatialPackageSmokeFixtures(Root);
		if (!bRemoved) { UE_LOG(LogTemp, Error, TEXT("Spatial smoke cleanup refused or failed for root=%s"), *Root); }
		return bRemoved ? 0 : 1;
	}
	if (FParse::Param(*Params, TEXT("AuditSpatialAssets")))
	{
		return AuditSpatialAssets() ? 0 : 1;
	}
	if (FParse::Param(*Params, TEXT("WriteSpatialPackageSmoke")))
	{
		const bool bWritten = WriteSpatialPackageSmokeFixtures();
		if (!bWritten) { UE_LOG(LogTemp, Error, TEXT("Spatial smoke map generation failed; no fixture success manifest emitted")); }
		return bWritten ? 0 : 1;
	}
#endif
	return 2;
}
