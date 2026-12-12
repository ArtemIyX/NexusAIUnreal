#include "NexusUtilityFixtureSetFactory.h"
#include "Utility/NexusUtilityFixtureSet.h"

UNexusUtilityFixtureSetFactory::UNexusUtilityFixtureSetFactory()
{
	SupportedClass = UNexusUtilityFixtureSet::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UNexusUtilityFixtureSetFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext*)
{
	return Class && Class->IsChildOf(SupportedClass) ? NewObject<UNexusUtilityFixtureSet>(Parent, Class, Name, Flags | RF_Transactional) : nullptr;
}
