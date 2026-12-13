#include "NexusAI.h"

#include "Runtime/UtilityClientPump.h"
#include "Runtime/SpatialClientPump.h"

void FNexusAIModule::StartupModule()
{
}

void FNexusAIModule::ShutdownModule()
{
	Nexus::AIRuntime::ShutdownWorldRuntimeClients();
	Nexus::Utility::ShutdownUtilityClients();
}

IMPLEMENT_MODULE(FNexusAIModule, NexusAI)
