#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

namespace Nexus::Utility
{
class NEXUSUTILITY_API FNexusUtilityModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
};
}
