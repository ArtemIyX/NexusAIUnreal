#pragma once

#include "Exporters/Exporter.h"
#include "Factories/Factory.h"
#include "NexusSpatialQueryProgramFactory.generated.h"

UCLASS()
class UNexusSpatialQueryProgramFactory final : public UFactory
{
	GENERATED_BODY()

public:
	UNexusSpatialQueryProgramFactory();
	virtual FText GetDisplayName() const override;
	virtual uint32 GetMenuCategories() const override;
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn) override;
};

UCLASS()
class UNexusSpatialQueryProgramExporter final : public UExporter
{
	GENERATED_BODY()

public:
	UNexusSpatialQueryProgramExporter();
	virtual bool ExportBinary(UObject* Object, const TCHAR* Type, FArchive& Ar, FFeedbackContext* Warn,
		int32 FileIndex, uint32 PortFlags) override;
};
