#pragma once

#include "Commandlets/Commandlet.h"
#include "NexusUtilityFixtureTestAssetsCommandlet.generated.h"

UCLASS()
class UNexusUtilityFixtureTestAssetsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UNexusUtilityFixtureTestAssetsCommandlet();
	virtual int32 Main(const FString& Params) override;
};
