#pragma once

#include "Factories/Factory.h"
#include "NexusUtilityProfileFactory.generated.h"

UCLASS()
class UNexusUtilityProfileFactory : public UFactory
{
	GENERATED_BODY()

public:
	UNexusUtilityProfileFactory();
	UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};
