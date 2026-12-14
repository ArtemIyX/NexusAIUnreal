#pragma once

#include "CoreMinimal.h"

namespace Nexus::Utility
{
class FUtilityFixtureCliPaths
{
public:
	[[nodiscard]] static bool Read(const FString& Params, TArray<FString>& Out);

private:
	[[nodiscard]] static bool Discover(TArray<FString>& Out);
	[[nodiscard]] static bool Parse(FStringView Requested, TArray<FString>& Out);
};
}
