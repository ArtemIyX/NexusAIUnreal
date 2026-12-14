#include "NexusUtilityProfileFactory.h"
#include "Utility/NexusUtilityProfile.h"

UNexusUtilityProfileFactory::UNexusUtilityProfileFactory()
{
	SupportedClass = UNexusUtilityProfile::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UNexusUtilityProfileFactory::FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext*)
{
	return Class && Class->IsChildOf(SupportedClass) ? NewObject<UNexusUtilityProfile>(Parent, Class, Name, Flags | RF_Transactional) : nullptr;
}
