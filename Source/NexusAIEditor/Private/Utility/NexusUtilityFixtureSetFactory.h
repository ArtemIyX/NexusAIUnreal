#pragma once

#include "Factories/Factory.h"
#include "NexusUtilityFixtureSetFactory.generated.h"

UCLASS()
class UNexusUtilityFixtureSetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UNexusUtilityFixtureSetFactory();
	UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};
