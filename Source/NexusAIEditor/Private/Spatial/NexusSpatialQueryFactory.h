#pragma once

#include "Factories/Factory.h"
#include "NexusSpatialQueryFactory.generated.h"

UCLASS()
class UNexusSpatialQueryFactory final : public UFactory
{
	GENERATED_BODY()

public:
	UNexusSpatialQueryFactory();
	UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};
