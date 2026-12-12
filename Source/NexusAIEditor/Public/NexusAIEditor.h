#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "Modules/ModuleManager.h"

class FNexusAIEditorModule : public IModuleInterface
{
public:
    virtual void StartupModule() override;
    virtual void ShutdownModule() override;

private:
	void RegisterPreviewVisualizer();

	FDelegateHandle PostEngineInit;
	bool bHasPreviewVisualizer = false;
};
