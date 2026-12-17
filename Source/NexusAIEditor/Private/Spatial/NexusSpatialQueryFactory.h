#pragma once

#include "Factories/Factory.h"
#include "NexusSpatialQueryFactory.generated.h"

UCLASS()
class UNexusSpatialQueryFactory final : public UFactory
{
	GENERATED_BODY()

public:
	UNexusSpatialQueryFactory();
	virtual FText GetDisplayName() const override;
	virtual uint32 GetMenuCategories() const override;
	UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};
