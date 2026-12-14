#pragma once

#include "Commandlets/Commandlet.h"
#include "NexusUtilityFixturesCommandlet.generated.h"

UCLASS()
class NEXUSAIEDITOR_API UNexusUtilityFixturesCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UNexusUtilityFixturesCommandlet();
	virtual int32 Main(const FString& Params) override;
};
