#pragma once

#include "Spatial/NexusSpatialQueryProgram.h"
#include "UObject/StrongObjectPtr.h"

namespace Nexus::Spatial::Editor
{
class NEXUSAIEDITOR_API FSpatialProgramEditorJson
{
public:
	static constexpr int64 MaxFileBytes = 16 * 1024 * 1024;
	static constexpr int32 CurrentVersion = 2;

	[[nodiscard]] static FText Encode(const UNexusSpatialQueryProgram& Asset, FString& OutJson);
	[[nodiscard]] static FSpatialProgramEditorJson Decode(const FString& Json);
	[[nodiscard]] const UNexusSpatialQueryProgram* GetCandidate() const { return Candidate.Get(); }
	[[nodiscard]] const FText& GetError() const { return Error; }
	[[nodiscard]] const FString& GetErrorPath() const { return ErrorPath; }
	[[nodiscard]] int32 GetSourceVersion() const { return SourceVersion; }
	[[nodiscard]] const TArray<FText>& GetWarnings() const { return Warnings; }
	[[nodiscard]] bool ApplyTo(UNexusSpatialQueryProgram& Asset) const;

private:
	TStrongObjectPtr<UNexusSpatialQueryProgram> Candidate;
	FText Error;
	FString ErrorPath;
	TArray<FText> Warnings;
	int32 SourceVersion = 0;
};
}
