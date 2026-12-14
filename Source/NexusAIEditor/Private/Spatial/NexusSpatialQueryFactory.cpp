#include "NexusSpatialQueryFactory.h"
#include "Spatial/NexusSpatialQuery.h"

UNexusSpatialQueryFactory::UNexusSpatialQueryFactory()
{
	SupportedClass = UNexusSpatialQuery::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UNexusSpatialQueryFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext*)
{
	if (!Class || !Class->IsChildOf(SupportedClass))
	{
		return nullptr;
	}
	return NewObject<UNexusSpatialQuery>(Parent, Class, Name, Flags | RF_Transactional);
}
