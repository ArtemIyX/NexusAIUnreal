#include "NexusAI.h"

#include "Runtime/UtilityClientPump.h"

void FNexusAIModule::StartupModule()
{
}

void FNexusAIModule::ShutdownModule()
{
	Nexus::Utility::ShutdownUtilityClients();
}

IMPLEMENT_MODULE(FNexusAIModule, NexusAI)
