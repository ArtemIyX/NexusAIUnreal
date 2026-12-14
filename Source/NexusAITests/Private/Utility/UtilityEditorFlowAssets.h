#pragma once

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "CoreMinimal.h"

class UObject;
class UNexusUtilityProfile;
class UNexusUtilityFixtureSet;

namespace Nexus::Utility::Tests
{
class FUtilityEditorFlowAssets
{
public:
	~FUtilityEditorFlowAssets();
	[[nodiscard]] bool Create();
	[[nodiscard]] bool SaveProfile() const;
	[[nodiscard]] bool ReloadProfile();
	[[nodiscard]] bool OpenToolkit() const;
	[[nodiscard]] UNexusUtilityProfile* GetProfile() const { return Profile; }
	[[nodiscard]] UNexusUtilityFixtureSet* GetSet() const { return Set; }

private:
	[[nodiscard]] static bool Save(UObject& Asset);
	[[nodiscard]] static bool RejectsToolkit(UObject& Asset);
	[[nodiscard]] static FString GetFilename(const FString& PackageName);
	[[nodiscard]] FString Path(const TCHAR* Name) const;
	static void LabelProfile(UNexusUtilityProfile& Asset);
	static void ReleaseMount(FString MountPath, FString ContentPath);

	FString Root;
	FString Mount;
	FString Content;
	UNexusUtilityProfile* Profile = nullptr;
	UNexusUtilityFixtureSet* Set = nullptr;
};
}
#endif
