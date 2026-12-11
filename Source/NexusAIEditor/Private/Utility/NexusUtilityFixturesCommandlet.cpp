#include "Utility/NexusUtilityFixturesCommandlet.h"

#include "UtilityFixtureCliPaths.h"
#include "UtilityFixtureCliReport.h"
#include "Utility/UtilityFixtureRunner.h"
#include "Misc/Parse.h"

UNexusUtilityFixturesCommandlet::UNexusUtilityFixturesCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
	ShowErrorCount = false;
}

int32 UNexusUtilityFixturesCommandlet::Main(const FString& Params)
{
	using namespace Nexus::Utility;
	FString Filename;
	const bool bReport = FParse::Value(*Params, TEXT("Report="), Filename, false);
	FUtilityFixtureCliReport Output(bReport);
	TArray<FString> Paths;
	if ((bReport && Filename.IsEmpty()) || !FUtilityFixtureCliPaths::Read(Params, Paths))
	{
		FUtilityFixtureReport Invalid;
		Invalid.Outcome = EUtilityFixtureOutcome::InvalidSet;
		Output.Add(TEXT("<specify -All or -Sets=/Game/Path.Set[,/Game/Path.Other]>"), Invalid);
		return Output.Finish(Filename);
	}
	FUtilityFixtureRunner Runner;
	TSet<int32> SetIds;
	SetIds.Reserve(Paths.Num());
	for (const FString& Path : Paths)
	{
		const UNexusUtilityFixtureSet* Set = Cast<UNexusUtilityFixtureSet>(FSoftObjectPath(Path).TryLoad());
		if (!IsValid(Set) || SetIds.Contains(Set->SetId))
		{
			FUtilityFixtureReport Invalid;
			Invalid.SetId = IsValid(Set) ? Set->SetId : 0;
			Invalid.Outcome = EUtilityFixtureOutcome::InvalidSet;
			Output.Add(Path, Invalid);
			continue;
		}
		SetIds.Add(Set->SetId);
		Output.Add(Path, Runner.RunSet(*Set));
	}
	return Output.Finish(Filename);
}
