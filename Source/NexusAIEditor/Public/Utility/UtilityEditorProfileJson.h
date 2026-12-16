#pragma once

#include "Utility/NexusUtilityProfile.h"
#include "UObject/StrongObjectPtr.h"

namespace Nexus::Utility
{
class NEXUSAIEDITOR_API FUtilityEditorProfileJson
{
public:
	static constexpr int64 MaxFileBytes = 64 * 1024 * 1024;
	static constexpr int32 CurrentVersion = 2;

	[[nodiscard]] static FText Encode(const UNexusUtilityProfile& Asset, FString& OutJson);
	[[nodiscard]] static FUtilityEditorProfileJson Decode(const FString& Json);

	[[nodiscard]] const UNexusUtilityProfile* GetCandidate() const { return Candidate.Get(); }
	[[nodiscard]] const FText& GetError() const { return Error; }
	[[nodiscard]] const FString& GetErrorPath() const { return ErrorPath; }
	[[nodiscard]] int32 GetSourceVersion() const { return SourceVersion; }
	[[nodiscard]] bool ApplyTo(UNexusUtilityProfile& Asset) const;

private:
	TStrongObjectPtr<UNexusUtilityProfile> Candidate;
	FText Error;
	FString ErrorPath;
	int32 SourceVersion = 0;
};
}
