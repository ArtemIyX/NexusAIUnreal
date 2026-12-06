#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

namespace Nexus::Utility
{
class FNexusUtilityModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;
};
}
