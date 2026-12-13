#pragma once

#include "Commandlets/Commandlet.h"
#include "NexusSpatialFixtureTestAssetsCommandlet.generated.h"

UCLASS()
class UNexusSpatialFixtureTestAssetsCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UNexusSpatialFixtureTestAssetsCommandlet();
	virtual int32 Main(const FString& Params) override;
};
